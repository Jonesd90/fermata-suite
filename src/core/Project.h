#pragma once
#include <set>
#include <map>
#include "Common.h"
#include "Preamp.h"
#include "Mixer.h"
#include "Takes.h"
#include "Edit.h"
#include "MasterDef.h"
#include "Denoise.h"
#include "ScreenLayout.h"
#include "ConsonantData.h"
#include <array>

namespace td
{
enum class TrackFormat { Mono, Stereo, Surround };

struct InputChannel
{
    juce::String   name;              // the name you gave it (shown everywhere)
    juce::String   driverName;        // the audio driver's own name for this channel
    PreampSettings preamp;
};

struct TrackDef
{
    juce::Uuid   id;
    juce::String name;
    TrackFormat  format = TrackFormat::Mono;
    int          surroundChannels = 6;   // used when format == Surround
    juce::uint32 colour = 0;             // the channel's colour as ARGB (0 = automatic); shown on the mixer strip and on the track in the take / edit windows
    bool         isLtc = false;          // the track that records the LTC (timecode) signal; it is shown in the take / edit windows only when LTC is switched on there
    std::array<int, kMaxTrackChannels> inputs;   // 0-based physical input of each channel of the track (-1 = none)
    std::shared_ptr<TrackLive> live = std::make_shared<TrackLive>();
    /** Spot-mic time alignment (see timealign::analyse): the track's role - 0 not used, 1 main, 2 spot, 3 distance. The role belongs to the track
        (where the mic is in the set-up); the delays and measurements belong to each piece (Project::alignSets). */
    int          alignRole = 0;
    /** 3.57.0: the microphones whose audio goes on this track, as the import reads them from the file names (compared without capitals, the words
        joined by single spaces: see tracklayout::canon) - remembered when an import is laid out like another take window, so a track renamed, or
        a mic whose name the matching could not see, is found again for the next piece. 'mics': files that go on the track whole (a mono file on a
        mono track, a stereo file on a stereo track); 'micsLeft' / 'micsRight': the mono files that go on the left / right side of a stereo track.
        Most of what the layout knows does not need these: it is read from the take files' own original names (TakeFile::sourceName). */
    juce::StringArray mics, micsLeft, micsRight;

    TrackDef() { inputs.fill (-1); }

    bool isArmed() const noexcept        { return live->armed.get(); }
    void setArmed (bool b) noexcept      { live->armed.set (b); }
    Monitor monitor() const noexcept     { return live->getMonitor(); }
    void setMonitor (Monitor m) noexcept { live->monitor.store ((int) m); }

    int channelCount() const
    {
        switch (format) { case TrackFormat::Mono: return 1; case TrackFormat::Stereo: return 2; default: break; }
        return juce::jlimit (3, kMaxTrackChannels, surroundChannels);
    }
    int inputOf (int c) const noexcept { return juce::isPositiveAndBelow (c, kMaxTrackChannels) ? inputs[(size_t) c] : -1; }
};

/** One track's last spot-mic measurement (see timealign::analyse), kept so the results can be looked at later - in post - and a spot's delay can
    follow a new pan without measuring again. */
struct AlignResult
{
    bool   measured = false;
    double leftMs = 0.0, rightMs = 0.0; bool hasLeft = false, hasRight = false;     // a spot's lead over the left / right main channels
    double arrivalMs = 0.0;                                                           // a distance mic: how much later than the main pair
    double spreadMs = 0.0;
    float  clarity = 0.0f, suggestedPan = 0.0f;
    float  suggestedPanR = 0.0f; bool suggestedStereo = false;                         // a stereo pair: suggestedPan for its left channel, this for its right
    bool   inverted = false;
    int    severity = 0;
    juce::String message;
};
/** One track in a piece's alignment: its delay (on or off) and the measurement it came from. */
struct AlignTrack
{
    double ms = 0.0;
    bool   on = false;
    AlignResult result;
};
/** A piece's spot-mic alignment: a take window's (measured on one of its takes), or an edit's own (measured on the edit, in post). People, mics,
    distances and the temperature change from piece to piece, so every piece keeps its own. The mixers use the set of the piece being recorded,
    played or worked on (Project::alignActive). */
struct AlignSet
{
    std::map<juce::String, AlignTrack> tracks;       // track id -> its delay and measurement
    juce::String measuredOn;                          // "Take 004 - Kyrie (the whole take, 6:12), 22 Oct 2026 21:30"
    bool hasDelays() const { for (auto& kv : tracks) if (kv.second.on && kv.second.ms > 0.0) return true; return false; }
    bool measured() const  { for (auto& kv : tracks) if (kv.second.result.measured) return true; return measuredOn.isNotEmpty(); }
    AlignTrack* find (const juce::Uuid& track) { auto it = tracks.find (track.toString()); return it != tracks.end() ? &it->second : nullptr; }
    const AlignTrack* find (const juce::Uuid& track) const { auto it = tracks.find (track.toString()); return it != tracks.end() ? &it->second : nullptr; }
};

/** The pitch pipe (its window, from the menu bar): kept with the project, as the outputs it plays to belong to this project's set-up. */
struct PitchPipeDef
{
    double refA = 440.0;                  // the reference: A4 in Hz
    int    temperament = 0;               // tuning::Temperament
    int    key = 0;                       // the key the tuning is built on (pitch class, 0 = C)
    bool   chordMode = false;             // the Chord tick box: notes are chosen first, then held together with Play
    int    chordTuning = 0;               // tuning::ChordTuning (chord mode only)
    float  levelDb = -14.0f;
    std::vector<int> outputs;             // the driver outputs it plays to (0-based)
    int    lowestC = 48;                  // the keyboard's lowest key (MIDI: 48 = C3); it shows two octaves from there
    float  tone = 0.35f;                  // 0 = soft ... 1 = bright (a low-pass that follows each note's pitch)
    bool   keyboard = false;              // the Keyboard sound tick box: a simple keyboard note instead of the reed
    bool   toTalkback = false;            // its To talkback button: also to the talkback pair, at the stage speaker mixer's Pitch pipe level (3.1.0)
};

/** The click (its window, from the menu bar): the tempo, the bar, the sound and where it goes. Switched on and off by hand (never saved as on). */
struct ClickDef
{
    double bpm = 100.0;
    int    beatsPerBar = 4, beatUnit = 4;
    bool   accent = true;
    int    sound = 0;                     // ClickTrack::Sound (0 = Click: the one a new project starts with since 4.2.13; it was 2 = Soft)
    float  levelDb = -14.0f;
    bool   quaverTicks = false;           // a hi-hat on every quaver, whatever the sound
    float  tickDb = -20.0f;               // how far below (or, since 4.2.13, above: -40 .. +20) the beat those ticks sit
    std::vector<int> outputs;
    bool   toTalkback = false;            // its To talkback button: also to the talkback pair, at the stage speaker mixer's Click level (3.1.0)
};

/** An Int Bus (fed by audio tracks / other Int Buses, goes to tracks and buses) or an Ext Bus
    (fed by tracks / Int Buses, MUST go to driver outputs or nowhere). */
/** An Int Bus or an Ext Bus. 3.39.0: its channel format (Surround.h); stereo unless it is made or changed to a surround format (saved as "format",
    only when not stereo, so an older project and an older fermata both read stereo). */
struct BusDef { juce::Uuid id; juce::String name; bool external = false; juce::uint32 colour = 0; BusFormat format = BusFormat::Stereo; };

/** A VCA fader: one of up to 16, numbered 1 .. 16 (the number is kept when others are removed). It carries no audio: in each mixer it controls the level of the audio tracks and
    Int Buses chosen for it there (see VcaState). Written "4 - Strings" when it has a name. */
struct VcaDef
{
    juce::Uuid id; int number = 1; juce::String name; juce::uint32 colour = 0;
    juce::String label() const { return juce::String (number) + (name.trim().isNotEmpty() ? " - " + name.trim() : juce::String()); }
};

enum class NodeKind { None, Track, IntBus, ExtBus, Vca };
enum class SendResult { Refused, Changed, RoutingChanged };
struct OutputDef { juce::String name; juce::String driverName; };

/** Builds a processor from a saved description + state (the app supplies a VST3 implementation). */
using InsertFactory = std::function<std::unique_ptr<InsertProcessor> (const juce::String& description,
                                                                      const juce::String& stateBase64)>;

/** The whole session: design (inputs / tracks / effects channels / outputs), mixers and take windows. */
/** Which parts of a mixer a copy takes: faders (levels, mutes, solos, output buttons), sends, pans, plug-in inserts. */
struct MixParts { bool faders = true, sends = true, pan = true, inserts = true; bool clearEmptySlots = false; };   // clearEmptySlots (3.27.1): a slot the snapshot has empty is emptied (a revert / undo), else left as it is (a paste adds to what is there)

class Project : public juce::ChangeBroadcaster
{
public:
    Project();

    // --- design (message thread) ---
    std::vector<InputChannel> inputs;
    std::vector<TrackDef>     tracks;
    std::vector<BusDef>        buses;
    std::vector<OutputDef>    outputs;
    std::vector<int> crMicInputs;  // the driver inputs that make up the Control Room mic: any number of them (empty = none)
    /** The stage speaker mixer (main window, top right): what the TB pair carries. Indexed by driver input (grown as needed); 0 dB and centre = the old behaviour. */
    std::vector<float> stageGainDb, stagePan;
    float stagePlaybackDb = 0.0f, stageOutputDb = 0.0f;
    float stageClickDb = 0.0f, stagePipeDb = 0.0f;     // the Click and Pitch pipe boxes: those two, when their To talkback button is on (3.1.0; one box each since 3.1.1)
    float stageGainOf (int input) const { return input >= 0 && input < (int) stageGainDb.size() ? stageGainDb[(size_t) input] : 0.0f; }
    float stagePanOf (int input) const  { return input >= 0 && input < (int) stagePan.size() ? stagePan[(size_t) input] : 0.0f; }
    bool isCrMic (int input) const { return std::find (crMicInputs.begin(), crMicInputs.end(), input) != crMicInputs.end(); }
    // LTC (timecode as audio): the driver input it arrives on, the driver output Fermata sends its own on, and what that one is.
    int    ltcInput = -1, ltcOutput = -1;
    bool   ltcOutOn = false;
    int    ltcOutFormat = 1;                  // see LtcGenerator::formatInfo (1 = 25 fps)
    int    ltcOutStartMode = 0;               // 0 = starts at the time of day on this computer's clock, 1 = starts at ltcOutStartSeconds
    double ltcOutStartSeconds = 0.0;
    // 3.56.0: timecode as MIDI (MTC) - the MIDI port it comes in on (then ltcInput is kMaxInputs - 1: the LTC the engine makes from it) and the
    // MIDI port Fermata's own is sent on as well as, or instead of, ltcOutput. By the port's name (as rtpMIDI names its session). Empty: none.
    juce::String ltcInPort, ltcOutPort;
    /** 3.57.0: the take window takes were last imported into (an import laid out "like another take window" offers it first). Null = none yet. */
    juce::Uuid lastImportWindow;
    // ---- spot-mic alignment (the Align window): every piece keeps its own set (a take window's id -> its set; an edit measured in post: the edit's id)
    std::map<juce::String, AlignSet> alignSets;
    juce::String alignActive;                 // whose set the mixers use now: the piece being recorded, played or worked on (set by the program)
    bool         alignEnabled = true;         // the A / B switch in the Align window: off, no track is delayed
    /** The set an edit plays with: its own (measured on the edit), else that of the take window most of its audio comes from. A take window: its own. */
    juce::String alignOwnerFor (bool isEdit, const juce::Uuid& id) const;
    AlignSet* alignSetOf (const juce::String& owner) { auto it = alignSets.find (owner); return it != alignSets.end() ? &it->second : nullptr; }
    const AlignSet* alignSetOf (const juce::String& owner) const { auto it = alignSets.find (owner); return it != alignSets.end() ? &it->second : nullptr; }
    /** How much later this track is heard now (samples at this rate): the active set's delay, if it is on and alignment is on. */
    double alignSamplesFor (const TrackDef& t, double sampleRate) const
    {
        if (! alignEnabled) return 0.0;
        const auto* set = alignSetOf (alignActive);
        const auto* at = set != nullptr ? set->find (t.id) : nullptr;
        return at != nullptr && at->on && at->ms > 0.0 ? at->ms * sampleRate / 1000.0 : 0.0;
    }
    /** The delays a piece plays with, as text (for knowing when a render is out of date). */
    juce::String alignSignature (const juce::String& owner) const
    {
        juce::String s = alignEnabled ? "on" : "off";
        if (const auto* set = alignSetOf (owner)) for (auto& kv : set->tracks) if (kv.second.on && kv.second.ms > 0.0) s << ";" << kv.first << "=" << juce::String (kv.second.ms, 3);
        return s;
    }
    PitchPipeDef pitchPipe;                   // the pitch pipe's settings (not an undo step)
    ClickDef     click;                       // the click's settings (not an undo step)
    /** The mixer the Stream Deck's second Mixer key opens (null = the first mixer after the processing mixer). */
    juce::Uuid altMixer = juce::Uuid::null();
    /** Index in 'mixers' of the Alt Mixer, or -1 when there is only the processing mixer. */
    int altMixerIndex() const
    {
        const int ce = cueEnd();
        for (int i = 1; i < ce; ++i) if (mixers[(size_t) i]->id == altMixer) return i;
        return ce > 1 ? 1 : -1;
    }
    /** The mixers are kept in this order: the processing mixer, the cue mixers, then the Edit mixers (one per Edit). This is the index of the first Edit mixer (= the number of the others). */
    int cueEnd() const
    {
        int n = 0;
        for (auto& m : mixers) { if (! m->editId.isNull()) break; ++n; }
        return n;
    }
    /** The mixer that belongs to this Edit (nullptr if it has none). */
    MixerState* mixerOfEdit (const juce::Uuid& editId) const
    {
        if (editId.isNull()) return nullptr;
        for (auto& m : mixers) if (m->editId == editId) return m.get();
        return nullptr;
    }
    /** Gives every Edit its own mixer (a copy of the processing mixer's settings and output routing when it is made), names them after their Edits and removes the ones whose Edit is gone.
        Returns true if anything changed (the caller announces that with structureChanged()). */
    bool syncEditMixers();
    std::vector<int> tbOutputs;   // the talkback pairs: each is the first driver output of a stereo pair (that output and the next); any number; the last output alone is mono
    std::vector<std::unique_ptr<MixerState>>   mixers;
    std::vector<std::unique_ptr<TakeWindowDef>> takeWindows;
    std::vector<std::unique_ptr<EditDef>>      edits;
    MasteringDef mastering;                                     // the Mastering window: Virtual Master export list and the CD (DDP) layout
    /** The room tone of the recording, learned once (the Room tone button of an edit window: from a take marked as the room tone, or from marks 1 - 2
        of the edit) and kept with the project: every track's noise profile, per channel of its file and for the mono mix the pictures show. The ReTouch
        and Noise mode windows denoise with it. */
    struct RoomToneTrack { juce::Uuid trackId; juce::String trackName; std::vector<denoise::Profile> perChannel; denoise::Profile mono; };
    struct RoomTone
    {
        juce::String source;                                    // "00:34 - 00:51 of take 8 of New World" (for the windows' labels)
        std::vector<RoomToneTrack> tracks;
        bool valid() const { return ! tracks.empty(); }
        const RoomToneTrack* forTrack (const juce::Uuid& id) const { for (auto& t : tracks) if (t.trackId == id) return &t; return nullptr; }
    };
    RoomTone roomTone;
    /** 3.22.0: for each file sent to a linked program - RX, Melodyne ... - (full path), the time it was last changed (ms) that Fermata has already dealt with: as written, or as brought
        in or turned down after a save in RX. A newer time is a new save. Saved with the project and not an undo step, so Ctrl+Z after a file came back does not bring
        it straight back in again, and a save made while Fermata was closed is noticed at the next start. */
    std::map<juce::String, juce::int64> rxSeen;
    /** The consonants kept for moving and re-use (3.6.0, the ReTouch window's Consonants tab): their audio is in consonantsFolder(), one float WAV per track.
        Saved with the project; not an undo step (Ctrl+Z never takes one off the list). */
    std::vector<ConsonantDef> consonants;
    const ConsonantDef* findConsonant (const juce::Uuid& id) const { for (auto& c : consonants) if (c.id == id) return &c; return nullptr; }
    juce::File consonantsFolder() const { return projectFolder().getChildFile ("Consonants"); }
    /** The project's sample rate (3.9.0): chosen when the project is made (44.1, 48, 96 or 192 kHz: see kProjectRates), saved with it. The engine
        runs at it (behind the live converter when the audio device runs at another) and every take is recorded at it - Record is refused while the
        engine is at another rate. 0 = not chosen: a project from before 3.9.0, whose rate audioRate() then takes from its takes (and saves); one with no
        takes is asked for it. Changed only while the project has no takes. Saved in the project file; not an undo step. */
    double sampleRate = 0.0;
    /** 3.40.0: the post-fader insert slot (Project menu > Post-fader slots): every audio track and bus gets one more insert slot, AFTER its fader
        (StripState / BusState slots[kPostSlot]), shown under the fader. While this is off the slots are hidden and the engine leaves them out of the
        sound (a plug-in kept in one stays there, settings and all, for when it is switched on again). Saved as "postFaderSlots" (only when on). */
    bool postFaderSlots = false;
    /** The plug-ins sitting in post-fader slots, "name on channel" (for the question before the slots are switched off). Message thread. */
    juce::StringArray postSlotPlugins() const;
    /** Missing audio files the user chose to ignore for good (3.15.0: "Ignore missing files permanently" when the project opens), by full path: the
        missing-file checks (at the open, Find missing audio files) leave them out. A file that is there again is used as before. Saved with the
        project as "ignoredMissingAudio"; Project menu > "Look for the ignored missing files again" empties it. Not an undo step. */
    std::set<juce::String> ignoredMissing;
    /** Adds every audio file the project uses that is missing now (a full check, not the quick one) to ignoredMissing. Returns how many were added. */
    int ignoreMissingAudio();
    static constexpr double kProjectRates[4] = { 44100.0, 48000.0, 96000.0, 192000.0 };
    /** At least one take in any take window (the rate can then no longer be changed). */
    bool hasTakes() const { for (auto& w : takeWindows) if (! w->groups.empty()) return true; return false; }
    static juce::var roomToneToVar (const RoomTone&);
    static RoomTone roomToneFromVar (const juce::var&);
    std::vector<std::unique_ptr<MixerState>>   retiredMixers;   // removed mixers (and those of a project that was open before) stay alive until the audio thread has certainly left them: see freeRetiredMixers
    void retireAllMixers();
    /** Frees the retired mixers and their plug-ins. Only once the engine has swapped to a plan that no longer knows them (AudioEngine::rebuildPlan
        with the old plan freed) and their plug-ins' windows are closed: the program calls this (AppContext), not the project. */
    void freeRetiredMixers (size_t count) { retiredMixers.erase (retiredMixers.begin(), retiredMixers.begin() + (std::ptrdiff_t) juce::jmin (count, retiredMixers.size())); }
    juce::String name { "Untitled" };

    /** Makes the input / output lists match the audio driver (names are kept for channels that already existed). */
    void syncWithDevice (const juce::StringArray& inputNames, const juce::StringArray& outputNames);
    /** The name to show for input i: your name for it, falling back to the driver's. */
    juce::String inputLabel (int i) const;
    /** The device behind a driver input and its channel on it, "THAP-12", "Anubis-2": from the preamp driver when the device is connected, else from
        the Preamps setup (ANEMAN's patching, or the device's first input and the ones that follow it up to the next device). "" when no device covers it. */
    juce::String inputDeviceLabel (int i) const;
    juce::String inputTag (int i) const;                       // "36-BHAP-12": the ASIO number, the device, the channel in the device (two digits each); else "36-" and the driver's name
    /** The short name of a driver input for the strips and the lists: the device label, or else the driver's own name without the part every input's
        name begins with ("MAD Input 12" -> "Input 12" when they all start "MAD "). */
    juce::String inputShortName (int i) const;
    juce::String driverNamePrefix() const;                       // (remembered for the driver names it was worked out for; message thread)
    /** Sets the optional name of an input; mono tracks on it that still have an automatic name follow it (so it shows at the top of the mixer strip). */
    void setInputName (int i, const juce::String& name);
    juce::String outputLabel (int i) const;
    void setInputCount (int n);
    void setOutputCount (int n);
    TrackDef& addTrack (const juce::String& trackName, TrackFormat f, int firstInput);
    void moveTrack (int from, int to);
    int moveTracks (std::vector<int> rows, int insertBefore);       // 4.1.0: several together; returns where the first of them is afterwards (-1: nothing moved)
    /** Gives the track its inputs: channel 0 gets 'first', channel 1 gets first+1, ... (clipped to the inputs that exist). */
    void assignInputsFrom (TrackDef&, int first) const;
    void removeTrack (int index);
    /** 3.58.0: strips about to leave the project (tracks, a bus, a VCA): in every mixer, a bus or VCA moved right after one of them takes the strip
        before it instead (MixerState::stripPlaces, StripOrder.h), so it stays where it is in the window. Called by the removals here. */
    void forgetStrips (const std::vector<juce::Uuid>& going);
    BusDef& addBus (const juce::String& busName, bool external = false, BusFormat format = BusFormat::Stereo);
    /** 3.39.0: the channel format of a bus (stereo for anything else: an audio track, an unknown id). */
    BusFormat busFormat (const juce::Uuid&) const;
    /** 3.39.0: changes a bus's format. A surround Ext Bus is never a main output (the mixers' 'Main' and talkback stay stereo), so its Main tick goes;
        the monitor formats (+ headphones) only suit an Ext Bus. Every plug-in on the bus, and in the sends going into it, is prepared again for the
        new layout (applySlotLayouts). False if the format does not suit that bus (or there is no such bus). */
    bool setBusFormat (const juce::Uuid& bus, BusFormat);
    /** 4.3.0 (the immersive mix: docs/IMMERSIVE.md): a bus's format in one mixer - the mixer's own (BusState::fmt) when it has one, else the
        project's. Only an immersive mix gives its buses formats of their own. */
    BusFormat busFormat (const MixerState&, const juce::Uuid&) const;
    /** 4.3.0: gives a bus a format of its own in an immersive mix (its encoder bus's room; an Int Bus converted to surround - "Convert to
        surround bus"). The plug-ins on it, and in the sends going into it, are prepared again for the new layout: each keeps its settings, and
        says in its slot's tooltip when it cannot run in that layout (InsertProcessor::layoutNote). False: the mixer does not hold an immersive
        mix, there is no such bus, or the format does not suit it (the two monitor formats are the Dolby Atmos Composer's). */
    bool setMixBusFormat (MixerState&, const juce::Uuid& bus, BusFormat);
    /** 4.3.0: the encoder bus of a mixer that holds an immersive mix - its first main Ext Bus, when that is a surround bus there. Null otherwise. */
    BusState* encoderBus (const MixerState&) const;
    /** 4.3.0: what feeds a mixer's encoder bus directly - what the Dolby Atmos file will hold. Each: the track or Int Bus, how many channels it
        brings, whether it is in the bed, and the output or send that carries it. In the mixer's order (tracks, then Int Buses). */
    struct EncoderSource { juce::Uuid id; juce::String name; NodeKind kind = NodeKind::Track; int channels = 1; BusFormat format = BusFormat::Stereo; bool bed = false; SendState* send = nullptr; bool viaOutput = true; };
    std::vector<EncoderSource> encoderSources (MixerState&) const;

    /** 4.5.0 (the immersive mix, build 3: the file): what the Dolby Atmos file of an immersive mix holds, channel by channel - ONE 7.1.2
        bed (ten channels, always: L R C LFE Lss Rss Lrs Rrs Lts Rts), then the OBJECTS, one channel each, in the order of encoderSources:
          a mono / stereo source that is an object   its own channel(s) as it leaves its fader, and where its panner has it (it may move);
          a source in the bed                        panned into the bed's ten channels (no object);
          a surround Int Bus                         its channels that are bed speakers go into the bed (5.1's Ls / Rs: the side
                                                     surrounds), every other one (the wides, the top fronts and rears) is a FIXED object
                                                     where that speaker is - as 3.40.0 wrote a bus.
        The engine captures exactly this when a render asks for the encoder's feeds (AudioEngine::setOfflineFeeds), and the Atmos tab writes
        it. An object's binaural render mode: its own (SendState::binMode); a fixed object's: the bed's, for the nearest bed speaker. */
    struct AtmosObject
    {
        juce::String name;
        int binaural = binaural::kDefaultMode;
        bool fixed = false;                       // a surround bus's speaker: it stays at x / y / z
        float x = 0.0f, y = 1.0f, z = 0.0f;
        juce::Uuid source;                        // the track or Int Bus it is of
        NodeKind kind = NodeKind::Track;
        int sourceChannels = 1, sourceChannel = 0;
        SendState* send = nullptr;                // the output or send that carries it (its panner)
    };
    struct AtmosFeed
    {
        enum class Kind { Object, Bed, Bus } kind = Kind::Object;
        SendState* send = nullptr;
        int firstObject = -1, objects = 0;        // its objects in AtmosLayout::objects (none for a bed source)
        std::vector<int> channelMap;              // Bus: for each of its channels, the file's channel it goes into (-1: nowhere)
    };
    struct AtmosLayout
    {
        static constexpr int kBedChannels = 10;
        std::vector<AtmosFeed> feeds;
        std::vector<AtmosObject> objects;
        int bedSources = 0;
        int channels() const noexcept { return kBedChannels + (int) objects.size(); }
        const AtmosFeed* feedOf (const SendState* s) const noexcept { for (auto& f : feeds) if (f.send == s) return &f; return nullptr; }
    };
    AtmosLayout atmosLayout (MixerState&) const;

    /** 4.3.0: the two mixes of an Edit's mixer (MixerState::immersive / restingMix).
        wholeMix: everything of the mix that is loaded, as data (strips, buses WITH their outputs and formats, VCAs, plug-ins with settings).
        applyWholeMix: puts such data into the mixer in place of what it holds (a mixer that is asleep: kept as saved, nothing started).
        hasImmersiveMix / isImmersive: has the Edit an immersive mix; is it the one loaded.
        generateImmersiveMix: makes the Edit's immersive mix from its stereo one - the same strips, levels, plug-ins and automation; its main
          output becomes a surround bus of format 'room' (the encoder bus) - and loads it. "" or why not.
        setImmersive: loads the Edit's immersive mix (true) or its stereo one; the other rests. The Edit's automation goes with it. "" or why not.
        removeImmersiveMix: forgets the Edit's immersive mix (the stereo one is loaded first if it is not). "" or why not.
        matchLanesToMixes: an Edit whose automation is the other mix's set (an Undo or a frozen version brought the Edit back as it was) gets the
          right set. True if any was swapped. Called wherever the mixers are synced. */
    juce::var wholeMix (const MixerState&) const;
    /** 4.3.0: the STEREO mix of a mixer as a balance with its plug-ins (what mixSnapshot (m, true) gives for a mixer that holds its stereo mix):
        taken from the resting mix when the immersive one is loaded. The frozen versions of an edit belong to its stereo mix - a version frozen
        while the immersive mix is loaded keeps this - and keepStereoAutomation makes the frozen copy of the edit hold the stereo automation. */
    juce::var stereoMixSnapshot (const MixerState&) const;
    static void keepStereoAutomation (EditDef& frozenCopy);
    void applyWholeMix (MixerState&, const juce::var&);
    bool hasImmersiveMix (const juce::Uuid& editId) const;
    bool isImmersive (const juce::Uuid& editId) const;
    juce::String generateImmersiveMix (const juce::Uuid& editId, BusFormat room);
    juce::String setImmersive (const juce::Uuid& editId, bool on);
    juce::String removeImmersiveMix (const juce::Uuid& editId);
    bool matchLanesToMixes();
    /** Which mix of each Edit's mixer a render copy holds: the one loaded (a bounce is of what is heard), or one of the two whatever is loaded
        (a stereo deliverable is the stereo mix even while the immersive one is being worked on; an Atmos file the immersive one). An Edit
        without an immersive mix has its stereo one in every case. */
    enum class MixChoice { AsLoaded, Stereo, Immersive };
    /** 3.39.0: the layout a plug-in in each insert slot is prepared with (see InsertSlot::setLayout): a bus's own slots get its format; a send's (and an
        output's) slots get the format of where it goes, as that is what they process; a strip's own slots stay stereo. Cheap when nothing changed
        (called by syncMixers, so on every plan the engine builds). Message thread. */
    void applySlotLayouts();
    /** 3.39.0: a plug-in that joins the live Dolby Atmos mix by itself (the Dolby Atmos Composer, its Beams, Spacelab and its Beams): a render copy
        must not start one (cloneForRender), since only one Composer can run on a computer and a copy of a Beam would join the live mix. */
    enum class AtmosLink { None, Composer, Beam, Spacelab };
    static AtmosLink atmosLinkOf (const juce::String& pluginDescription);
    /** Whether any mixer of the project has the Dolby Atmos Composer in an insert. */
    bool hasAtmosComposer() const;
    void removeBus (int index);
    /** Moves a bus up (-1) or down (+1) among the buses of its own kind (Int or Ext). */
    void moveBus (int index, int delta);
    /** Global indices (into 'buses') of the Int Buses / Ext Buses, in the order they were added or arranged. */
    std::vector<int> busIndices (bool external) const;
    BusDef* findBus (const juce::Uuid&);
    // --- VCAs (message thread)
    std::vector<VcaDef> vcas;                   // sorted by number
    /** Adds a VCA with the lowest free number (nullptr when all 16 are in use). */
    VcaDef* addVca (const juce::String& vcaName = {}, bool inProcessingAndEditMixers = false);
    void showVca (MixerState& mixer, const VcaDef& vca, bool shown);
    void removeVca (const juce::Uuid& id);
    VcaDef* findVca (const juce::Uuid&);
    const VcaDef* findVca (const juce::Uuid&) const;
    VcaDef* vcaByNumber (int number);
    /** Puts the audio track or Int Bus 'node' under (or takes it from) the VCA of 'mixer'. */
    void setVcaMember (MixerState& mixer, const VcaDef& vca, const juce::Uuid& node, bool on);
    bool isVcaMember (const MixerState& mixer, const VcaDef& vca, const juce::Uuid& node) const;
    NodeKind kindOf (const juce::Uuid&) const;
    /** Gives an audio track or a bus its own colour (ARGB; 0 = back to the automatic colour). Everything that shows the channel repaints. */
    void setChannelColour (const juce::Uuid&, juce::uint32 argb);
    /** The colour you gave the channel (0 = none, the interface picks one). */
    juce::uint32 channelColour (const juce::Uuid&) const;
    juce::String nodeName (const juce::Uuid&) const;
    /** Which Ext buses (of which mixers) feed driver output 'out' (0-based), e.g. "Processing mixer: Out"; empty if none. */
    juce::String outputFedBy (int out) const;
    /** The driver outputs the Ext buses of one mixer go to, e.g. "Out -> 1-2, Foldback -> 3-4"; "(no outputs)" if none. */
    juce::String mixerOutputsText (const MixerState&) const;
    /** The sends of a track or bus in a mixer (nullptr if the id is neither, or an Ext Bus). */
    SendList* sendsOf (MixerState&, const juce::Uuid& nodeId) const;
    /** 3.23.0: the buses a track's or Int Bus's strip shows a send dial for in this mixer, in order. The buses its fader already feeds (its output on, to
        'Main' = every Ext Bus ticked Main out, or to one chosen bus) are left out - the fader and a dial would double up - unless that send is already
        turned up (then it stays, so it can be seen and turned off). An Ext Bus ticked Main out that the fader does not feed comes first; then the Int
        Buses, then the other Ext Buses. Empty for an Ext Bus or an unknown id. */
    std::vector<juce::Uuid> sendDialBuses (MixerState&, const juce::Uuid& nodeId) const;
    /** 3.23.0: does the fader of track / Int Bus 'nodeId' already send it to 'bus' (its output on, and 'bus' its chosen place or an Ext Bus ticked Main out
        while the output is 'Main')? */
    bool faderFeeds (MixerState&, const juce::Uuid& nodeId, const juce::Uuid& bus) const;
    /** Could 'src' send to 'dest' in this mixer? Tracks and Int Buses can send to tracks, Int Buses and Ext Buses; never to themselves or in a loop.
        4.2.36: a loop through an OUTPUT counts too (routeLeadsTo). It used to look at the sends alone: a bus whose output went to a second bus
        could be given a send from that second bus, and the engine - which never runs a loop - left one of the two paths out without a word. */
    bool sendAllowed (const MixerState&, const juce::Uuid& src, const juce::Uuid& dest) const;
    /** 4.2.36: could the output of 'src' (a track or an Int Bus) go to bus 'dest' in this mixer? Null ('Main') always can; never to itself, and
        never to a bus that already leads back to 'src'. The output boxes of the mixers ask before they change anything. */
    bool outputAllowed (const MixerState&, const juce::Uuid& src, const juce::Uuid& dest) const;
    /** 4.2.36: does the sound of 'from' reach 'target' in this mixer - through sends that are turned up and outputs that are on (one set to
        'Main' goes to the Ext Buses, which lead nowhere)? A hidden strip counts as though it were shown. */
    bool routeLeadsTo (const MixerState&, const juce::Uuid& from, const juce::Uuid& target) const;
    /** Sets a send level (<= -60 dB = off). RoutingChanged means a send was switched on: the engine must re-plan. */
    SendResult setSendLevel (MixerState&, const juce::Uuid& src, const juce::Uuid& dest, float db);
    /** A project file's backup put back on purpose: its text with the lists of take window, edit and mixer files (and the windows / mixers kept in
        the file itself) taken from the project file there now ('currentText'), because those files are not put back - the windows and mixers
        open as they are now. Returns 'backupText' as it is when the current text cannot be read. */
    static juce::String backupWithCurrentWindows (const juce::String& backupText, const juce::String& currentText);
    MixerState& addMixer (const juce::String& mixerName);
    void removeMixer (int index);
    TakeWindowDef& addTakeWindow (const juce::String& windowName);
    void removeTakeWindow (int index);
    EditDef& addEdit (const juce::String& editName, const juce::Uuid& windowId);
    EditDef* findEdit (const juce::Uuid&);
    EditDef* editForWindow (const juce::Uuid& windowId);   // the first edit made from this take window
    TakeGroup* findTake (const juce::Uuid& windowId, const juce::Uuid& takeId);
    /** 3.76.0: the original recording behind one track of a piece that does not remember it itself (RegionFile::before is empty: an fx clip made
        before 3.76.0) - the take's own file for that track, or, when the take is no longer in its take window, the file another piece of the
        same take in this edit still plays whole. False: not known. For EditDef::revertToOriginal / takeOffFiles. */
    bool originalFileOf (const EditDef&, const EditRegion&, const RegionFile&, RegionFile::Before& out);
    TrackDef* findTrack (const juce::Uuid&);
    /** The tracks an edit shows, in its own order (all project tracks when the edit has no list of its own). Ids that no longer exist are skipped. */
    std::vector<const TrackDef*> editTracks (const EditDef&) const;
    /** 3.20.0 (the mixer's Match edit button): mixer m's audio strips made to match edit e's tracks - the strips of project tracks that are not among
        the edit's tracks are hidden (a solo on them let go of, as Hide on a name plate does), those of its tracks that were hidden come back.
        Returns { hidden, shown }. The caller rebuilds the engine's plan and tells the windows. */
    std::pair<int, int> matchMixerToEdit (MixerState& m, const EditDef& e) const;
    /** Where each window was last (window key -> "x y w h"), saved with the project so a window opens again where and how big it was left. Not an undo step, not a change. */
    std::map<juce::String, juce::String> windowBounds;
    /** The Display Organiser's saved layouts (the project's own; the program's built-in ones are not kept here). Saved with the project, not an undo step. */
    std::vector<LayoutDef> layouts;
    /** Track ids the edit's audio uses that are not in the project any more (so no mixer strip exists for them): id -> (name, channels). */
    std::vector<std::pair<juce::Uuid, std::pair<juce::String, int>>> missingTracksOf (const EditDef&) const;
    /** Puts a deleted track back under its old id (the mixers get a strip for it). */
    void restoreTrack (const juce::Uuid& id, const juce::String& trackName, int channels);
    /** Gives the edit its own track list (the current project order) if it has none yet. */
    void materialiseEditTracks (EditDef&) const;
    TakeWindowDef* findTakeWindow (const juce::Uuid&);

    /** Moves clips of a take window from one track to another, the takes staying where they are in time (an import that put them on new tracks of
        their own): the clip each of 'takes' has on 'fromTrack' goes onto 'toTrack' (a take with none there is passed over). The pieces of edits made
        from those takes go with them (an edit with a track list of its own gets 'toTrack' beside 'fromTrack'), and 'toTrack' is shown in the window
        again if it had been removed from it. Nothing moves if one of the takes already has audio on 'toTrack', if the clips' channels are not
        'toTrack's, or if either is the LTC track: canMoveTakeClips says why ("" = it can). Returns how many clips moved; 'editPieces' (optional)
        how many pieces of edits went with them. One change, so one undo step. */
    int moveTakeClips (const juce::Uuid& windowId, const juce::Uuid& fromTrack, const juce::Uuid& toTrack, const std::vector<juce::Uuid>& takes,
                       juce::String& why, int* editPieces = nullptr);
    juce::String canMoveTakeClips (const juce::Uuid& windowId, const juce::Uuid& fromTrack, const juce::Uuid& toTrack, const std::vector<juce::Uuid>& takes);
    /** The track whose name this track's name ends with ("VivienneSPOT1" ends with "SPOT1": an import that put the same word in front of every
        name), the longest such name; capitals and spaces at the ends do not count; number words at the end are taken off if that finds nothing
        (trackNamedIn). Not the LTC track. Null if there is none. */
    const TrackDef* trackNamedAtEndOf (const juce::Uuid& trackId) const;
    /** The track a name refers to: the longest track name it ends with (as trackNamedAtEndOf), else the same with the number words at its end taken
        off one at a time - "Rorate Caeli SPOT4 19 18" -> "SPOT4", "Rorate CaeliROOM 414 01" -> "ROOM 414" (an import that added the piece and take
        numbers). Never the LTC track nor 'except'; with 'channels' > 0 only a track with that many channels. Null if there is none. */
    const TrackDef* trackNamedIn (const juce::String& name, int channels = 0, const TrackDef* except = nullptr) const;
    /** The name without the number words at its end ("Rorate Caeli AB 20 19" -> "Rorate Caeli AB"; "SPOT4" stays as it is). */
    static juce::String withoutEndNumbers (const juce::String& name);
    /** Is there audio on this track anywhere in the project: a clip in a take window, or a piece (or overdub) of an edit? */
    bool trackHasAudio (const juce::Uuid& trackId) const;
    /** Deletes these tracks from the project at once (one structure change), passing over the LTC track and any track with audio on it somewhere
        (trackHasAudio), so nothing is lost. The audio files on the disk are not touched. Returns how many tracks went. */
    int removeEmptyTracks (const std::vector<juce::Uuid>& ids);

    /** Which parts of a mixer a copy takes: faders (levels, mutes, solos, output buttons), sends, pans, plug-in inserts. */
    using MixParts = td::MixParts;
    /** The balance of a mixer (levels, pans, mutes, solos, sends, effects returns - and optionally the plug-in inserts) as data. */
    juce::var mixSnapshot (const MixerState&, bool withInserts) const;
    /** Puts such a balance onto a mixer (its master level and output pair are left alone). */
    void applyMix (MixerState& to, const juce::var& snapshot, double sampleRate, int maxBlock, const MixParts& parts = {});
    /** 3.52.0: the plug-ins a snapshot (mixSnapshot with inserts) names, not bypassed, that 'm' - a mixer the snapshot was applied to - does not
        have running: the ones that would not start. For a render of a frozen version, which goes through the mixer as it was frozen. The
        channels' and buses' own slots are looked at (the post-fader slot too), not the slots of their sends. */
    juce::StringArray pluginsMissingFromSnapshot (const MixerState& m, const juce::var& snapshot) const;

    /** Makes sure every mixer has a strip per track and a return per effects channel. */
    void syncMixers();
private:
    MixerState& makeEditMixer (const EditDef&);
    juce::String findDriverNamePrefix() const;
    mutable juce::String prefixCache; mutable juce::uint64 prefixKey = 0; mutable bool prefixKnown = false;     // (driverNamePrefix: the last answer, and for which names)
public:
    /** The program sets this: strips created from now on have their output button on (so a new track is heard). Saved projects keep what they saved. */
    bool newStripsToMain = false;
    /** The program sets this when it only ever reads the project, which another program writes (fermata:Live's Fixer): load() then mends nothing on
        disk - a file it cannot read is read from its .bak, but neither is moved or copied (see filesync::readJsonWithBackup). */
    bool readOnlyLoads = false;

    // --- preamps ---
    /** Sets an input's preamp (and sends it to the hardware). 3.60.0: on an input of a stereo-linked pair, the other input is set the same. */
    void setPreamp (int inputIndex, const PreampSettings&);
    /** 3.60.0 (asked for on 23 November 2026): stereo-linked preamps - pairs of driver inputs (left, right) whose preamp controls move together:
        whatever the program sets on one (setPreamp: the main window's strips, the Stream Deck, the control surface) is set on the other too.
        Only the preamp controls: tracks, monitoring and everything else treat the two inputs as before. What the hardware reports by itself
        (adoptPreamp) is not copied. Saved with the project ("preampLinks"); a pair with an input the driver no longer has does nothing. */
    std::vector<std::pair<int, int>> preampLinks;
    int  preampPartner (int input) const noexcept;        // the other input of its pair, or -1
    bool isPreampLeft (int input) const noexcept;         // the left input of a pair
    /** Makes a pair (any pair either input was in goes); the right input takes the left one's settings at once. False if they cannot be paired. */
    bool linkPreamps (int left, int right);
    void unlinkPreamps (int input);
    /** Records what the hardware reports, without sending anything back to it. */
    void adoptPreamp (int inputIndex, const PreampSettings&);
    std::vector<PreampDeviceCfg> preampDevices;       // the Merging devices whose preamps Fermata controls (see Ravenna.h)
    std::shared_ptr<PreampDriver> preampDriver = std::make_shared<NullPreampDriver>();

    // --- plugins ---
    InsertFactory insertFactory;

    // --- files ---
    juce::File projectFile;
    juce::File readingFrom;                          // while a project file is being read: its folder (to find the files that live inside it)
    bool filesMoved = false;                         // set while reading: a recording was found by its path inside the project folder, not where it was saved (the project was moved or copied: every take is checked again)
    juce::File loadBase() const { return readingFrom != juce::File() ? readingFrom : projectFile.getParentDirectory(); }
    /** The project's own folder (where the .fermata file is) and its three working folders:
          Recorded Media            every recording made by the program
          _Bounced Media            what is bounced from the Take / Edit windows (4.1.0: with the underscore, so it is first in File Explorer)
          _Bounced Media/Mastered Audio  what is bounced from the Mastering window
          Analysis                  the takes' fingerprints for "the same place in another take" (3.4.0; made again if missing)
          Waveforms                 the coloured waveforms' cache (made again if missing) */
    juce::File projectFolder() const;
    juce::File audioFolder() const;                  // Recorded Media
    /** The saved copy of the comments imported on an edit: <project folder>/comments/<edit name> [id]/ holds the files that were imported and comments.json (the notes, ready to reload).
        A new import REPLACES the copy. Folders of edits that are gone are left alone. */
    juce::File commentsFolderFor (const EditDef& e) const;
    void saveCommentsCopy (const EditDef& e, const std::vector<juce::File>& importedFiles) const;
    void restoreSavedComments();                    // after a project is opened: an edit with no comments of its own gets its saved copy back (3.52.0: never one that has frozen versions)
    /** 3.52.0: the copy made to match the edit's comments as they are now - after they were taken away, or went to a frozen version: gone when
        the edit has none (so they are not "given back" at the next opening), rewritten otherwise. Nothing is done when no copy was ever kept. */
    void refreshCommentsCopy (const EditDef& e) const;
    /** 3.53.0: what is written ABOUT a take while it records - the markers made on it, its bars, its name, its note, Dud - kept safe during the
        take. The project is not saved while a take records (the disk is the recording's), so until now these were lost with the program if it
        stopped before Stop, though the sound was kept. saveTakeNotes writes them to <project folder>/Recovery/take-<id>.json (a small file, and
        only when something changed since it was last written; false when a write failed). When a project is opened, recoverTakeNotes gives
        them back to a take that was still recording when the program stopped (saved with length 0) - markers by their id, the other things
        where the take has none - and removes the files of takes that ended as they should. Returns how many takes got something back. */
    juce::File takeNotesFile (const juce::Uuid& takeId) const;
    bool saveTakeNotes (const TakeWindowDef&, const TakeGroup&);
    int recoverTakeNotes();
    /** Removes the files of every take but this one (a take that has just started: the ones before it are whole in the project). */
    void forgetTakeNotes (const juce::Uuid& keep);
    /** 3.54.0: an edit's mixer as the person has it, kept in a file for as long as the mixer is showing an older version's settings instead
        ("+ Mixer" on a frozen version's key in the Edit window: look and listen). If the program stops meanwhile - or the project is saved
        with the older settings in the mixer - the file is what the working mixer is put back from when the project is next opened
        (AppContext::restoreStashedMixers). <project folder>/Recovery/mixer-<mixer id>.json; false when it could not be written. */
    juce::File mixerStashFile (const juce::Uuid& mixerId) const;
    bool stashMixer (const MixerState&, const juce::var& workingState);
    void dropMixerStash (const juce::Uuid& mixerId);
    juce::File processingFolder() const;            // Processing Media: audio sent out with "Export for Processing"
    juce::File bouncedFolder() const;                // _Bounced Media (4.1.0; "Bounced Media" in a project made before that, until it is renamed)
    /** 4.1.0: a project folder from before 4.1.0 - it has "Bounced Media" and no "_Bounced Media". */
    static bool hasOldBouncedFolder (const juce::File& projectFolder);
    /** 4.1.0: renames "Bounced Media" to "_Bounced Media" (with everything in it). To be called while the project is NOT open - nothing of it is
        being read. What the project's files say is in "Bounced Media" is then found in "_Bounced Media" when they are read. False with the reason
        when the folder could not be renamed (a file in it open in another program): nothing has changed then. */
    static bool renameOldBouncedFolder (const juce::File& projectFolder, juce::String& error);
    /** 4.1.0: a full path as it was saved: one inside this project's "Bounced Media", when that has been renamed, is given in "_Bounced Media". */
    juce::String mapOldBouncedPath (const juce::String& path) const;
    /** 3.51.0: the scores. Each edit can have one PDF (EditDef::score); the file is COPIED into the project's "PDFs" folder when it is chosen, so
        that it is copied, moved and archived with the project. addScore returns an error text, or "" when the edit now has that score. */
    juce::File pdfsFolder() const;                   // PDFs
    juce::File tempoMapsFolder() const;              // Tempo maps (4.0.0: the tempo map files, see TempoMap.h)
    juce::File scoreFileFor (const EditDef&) const;  // the edit's score in that folder (a file that may not exist), or no file when it has none
    juce::String addScore (EditDef&, const juce::File& pdf);
    juce::File masteredFolder() const;               // _Bounced Media/Mastered Audio
    void createFolders() const;
    /** After a crash or power cut: recordings that were still being made have a header that says 'empty'. Puts the headers right and the takes' lengths,
        so everything that was recorded up to the moment it stopped is there. Returns a line for each take that was mended.
        Only takes that can have been cut off are opened (saved while still recording, or a file shorter than the take): the others are passed by
        their file size alone, so a project with thousands of recordings opens quickly. */
    juce::StringArray repairInterruptedRecordings();
    juce::File takeFolder (const TakeWindowDef&) const;
    /** quick: an automatic save (plug-ins hand over their last state unless it may have changed: see InsertProcessor::getStateBase64Quick).
        Writes everything before it returns (prepareSave + writeSave on this thread). */
    bool save (juce::String& error, bool quick = false);

    /** A window file that a save no longer needs: renamed (the new file has the same content: delete) or the window is gone (keep it in _removed). */
    struct OldWindowFile { juce::File file; bool renamed; };
    /** A save in two halves (2.102): the snapshot, made on the message thread by prepareSave (the project file's var, and plain copies of the windows
        whose files must be written again), and the writing, done by writeSave on any thread - the text, the files, the flush to the disk, tidying
        old window files away. The program writes its automatic saves on a thread of its own (BackgroundSaver), so they no longer hold it up. */
    struct SaveJob
    {
        juce::File projectFile, folder;                       // the project file and its folder
        juce::File pathsFrom;                                 // the folder audio paths inside the files are saved relative to (the project's own, also for a backup save)
        bool backup = false;                                  // 3.91.0: a save into the backup folder (see prepareBackupSave)
        juce::var root;                                       // the project file
        juce::var tracks; std::set<juce::String> trackIds;    // root's tracks (each window file lists the ones it uses)
        struct Window { juce::File file; juce::String id; std::shared_ptr<const TakeWindowDef> take; std::shared_ptr<const EditDef> edit; juce::var mixer; juce::var mixerFile; };
        std::vector<Window> windows;                          // the window files to write (a take window, an edit with its mixer, or a mixer file)
        std::vector<OldWindowFile> tidy;                      // window files to tidy away once the project file is written
        double prepareMs = 0.0, writeMs = 0.0;
    };
    /** Message thread: the snapshot of a save (nullptr without a project file). The project counts as saved from now on (dirty is cleared). */
    std::unique_ptr<SaveJob> prepareSave (bool quick);
    /** Any thread: writes a prepared save. 'windowsFailed' (optional): it stopped at a window file (the project file was not written). */
    static bool writeSave (SaveJob&, juce::String& error, bool* windowsFailed = nullptr);
    /** Message thread: a save that could not be written - the project is unsaved again, its windows' files are written again next time, the old files
        it was to tidy wait for the next save. */
    void saveFailed (const SaveJob&);
    /** The program sets this: waits for the saves being written on the saver's thread (and takes in their results) before anything else writes,
        reads or moves the project's files (save, load, deleting a window's file). */
    std::function<void()> settleBackgroundSaves;
    // ---- 3.91.0: the backup (asked for on 3 December 2026: "Can we make ALL auto saves be the backup save, and only the user selected 'save' ... be the
    //      only time the main file is overwritten"). fermata's automatic saves go into the folder "Automatic backup" inside the project folder: the project file
    //      and every window's file, at the same paths from there as the project's own have from the project folder, and with the same contents they
    //      would have there (audio paths are still relative to the project folder) - so putting the backup in place of the project is copying it
    //      over. The project's own files are written only by a save the person asks for. The backup has its own record of which window files it has
    //      (backupBooks). fermata:Live does not use any of this: it saves the project itself, as a recorder must.
    juce::File backupFolder() const { return projectFolder().getChildFile (kBackupFolderName); }
    static constexpr const char* kBackupFolderName = "Automatic backup";
    juce::File backupProjectFile() const { return backupFolder().getChildFile (projectFile.getFileName()); }
    /** Changed since the last backup save (or the last save). */
    std::atomic<bool> backupDirty { false };
    /** Message thread: the snapshot of a save into the backup folder (nullptr without a project file). 'dirty' stays as it is. Written with writeSave;
        a failure is told with saveFailed. */
    std::unique_ptr<SaveJob> prepareBackupSave();
    /** Is there a backup that was written after the project file was (the program ended without a save or a proper close)? */
    bool backupIsNewer() const;
    /** After a save of the project itself, or a proper close: the backup no longer says anything the project does not (its project file is deleted;
        its window files stay for the next backup to build on). */
    void forgetBackup();
    /** Copies the backup over the project's own files (each replaced file keeps its .bak), the project file last. The project is to be loaded again after. */
    static bool putBackupInPlace (const juce::File& projectFile, juce::String& error);
    /** 4.0.0 (asked for on 5 December 2026: after a crash the person keeps the last save, and chooses whether the recordings made since go
        "into previously used take window" or stay "ONLY on disc"). The take windows as the backup has them, read without touching this project
        (empty when there is no backup or it cannot be read). */
    std::vector<std::unique_ptr<TakeWindowDef>> backupTakeWindows() const;
    /** How many takes the backup has that this project does not (by their ids). */
    int takesOnlyInBackup() const;
    /** What was done with the takes only the backup has. */
    struct BackupTakes { int takes = 0, newWindows = 0, mended = 0, strangeTracks = 0; juce::StringArray names; };
    /** intoWindows: each take only the backup has is added to the take window it was recorded in, as the backup has it (its bars, name, note; the
        window's markers from that take on that this project does not have). A window this project does not have is made again, with those takes
        alone. What was written on a take that was still recording comes back (recoverTakeNotes); the caller then mends the files
        (repairInterruptedRecordings) and saves. Not intoWindows: nothing joins the project; the takes' files have their headers put right, so
        that they play (a take cut off by the crash says 'empty' otherwise). */
    BackupTakes adoptBackupTakes (bool intoWindows);
    bool saveAs (const juce::File&, juce::String& error);
    bool load (const juce::File&, juce::String& error);

    // ---- window files: every Edit is saved in its own .fmedit file (Edits folder) and every Take window in its own .fmtake file (Take Windows folder).
    //      The project file only lists them. The files are what is read when the project opens, and they are rewritten whenever the project is saved.
    struct WindowFile { juce::String rel; juce::String hash; };
    std::map<juce::String, WindowFile> windowFiles;     // window id -> its file (path from the project folder)
    // 3.91.0: the backup's own record of its window files (see prepareBackupSave)
    struct SaveBooks { std::map<juce::String, WindowFile> windowFiles; std::vector<OldWindowFile> oldWindowFiles; };
    SaveBooks backupBooks;
    bool backupStarted = false;                          // this session has written into the backup folder (what an earlier session left there is cleared first)
    std::vector<juce::var> missingWindowRefs;            // listed by the project file but not readable when it was opened: kept in the list so nothing is forgotten
    /** 3.46.1: the Mastering window's entries (the Virtual Master's items, the CD's clips) of edits whose file could not be read when the project was
        opened (missingWindowRefs), as the project file had them, each with its place in its list. They are not in 'mastering' - the windows only show
        edits that are there - but every save writes them back where they were, so an edit whose file is put back has its file name, tags, ISRC, pause
        and place on the CD again. (They used to be dropped at the open, and the next save wrote the project without them.) */
    struct ParkedMastering { int index = 0; juce::var entry; };
    std::vector<ParkedMastering> parkedMasterItems, parkedDdpClips;
    std::function<void()> onNewWindow;                   // the program sets this: called when an edit, take window or mixer is made, so its file is written at once
    std::function<void (MixerState&)> beforeInsertsReplaced;   // 3.27.1: the program sets this: called before applyMix replaces a mixer's plug-ins (their windows must close first)
    juce::StringArray loadNotes;                         // things to tell the person after the project was opened
    juce::String lastTakeNotes;                          // message thread: what saveTakeNotes last wrote (take id, then the text)
    /** The program sets this while a project opens: called now and then with what is being read and how far it has got (0..1, < 0 = not known),
        so a "please wait" window can show it. Nothing else depends on it. */
    std::function<void (const juce::String& what, double progress)> loadProgress;
    void reportLoad (const juce::String& what, double progress) const { if (loadProgress) loadProgress (what, progress); }
    /** 3.17.0: told when one take takes long to check at the open (repairInterruptedRecordings) - "take 17 of Salve Regina: 2.4 s" - for the opening log. */
    std::function<void (const juce::String&)> slowTakeLog;
    /** Reads a .fmedit / .fmtake file (from another project, or a copy) and adds it. Same-named windows get a number, ids that clash are renewed, tracks are matched by name.
        'missingFiles' (optional) is told how many of the audio files the imported window uses cannot be found. */
    bool importWindowFile (const juce::File&, juce::String& message, juce::Uuid* newId = nullptr, int* missingFiles = nullptr);
    /** 3.82.0: a mixer written out in words, a line for each strip and bus that carries anything: its levels, MUTE and SOLO, its plug-ins
        (and which are bypassed), where its output goes and every send with its level. For the log (a render writes the sheet of the mixer it
        renders) - what the mixer IS, read from the mixer itself and not from what a window shows. Message thread. */
    juce::StringArray mixerSheet (const MixerState&) const;
    /** Reads a .fmmix mixer file and adds it as a new mixer (the strips are matched with this project's tracks and buses by name). */
    bool importMixerFile (const juce::File&, juce::String& message);
    /** How many audio files used by the edits and take windows cannot be found (each file counted once, however many places use it). With 'quick',
        the files of takes found whole at the last open (verified) are not asked about - unless the project has moved since - so a big project is not
        slowed down: a file that went missing since then is found out when it is played, or by missingAudioCount() in full. */
    int missingAudioCount (bool quick = false) const;
    /** The project's rate: the one chosen for it (sampleRate, 3.9.0), or for a project from before that, the rate most of its takes and edits are at (a
        tie: the first found); 0 when neither is known (3.8.0: the engine runs at this rate, behind a live converter when the audio device runs at another
        - see AudioEngine::setProjectRate). Quick: no disk. */
    double audioRate() const;
    /** The missing audio files, each once, with where it is used ("Takes - Mass in B minor, 003 - Kyrie, ORTF L"). With 'quick', as missingAudioCount (true):
        the files of verified takes are not asked about (opening a big project with one file missing used to ask about every file of it again). */
    juce::StringArray missingAudioList (int atMost = 40, bool quick = false) const;
    /** What "Find missing audio files" did. */
    struct RelinkReport
    {
        int byName = 0, renamed = 0, unsure = 0, stillMissing = 0;     // files found by name; found renamed (by their length, rate, depth, channels ...); fitting several files; not found
        juce::StringArray found;                                        // "old name  ->  new name  (how)"
        juce::StringArray unsureLines;                                  // "old name: fits 3 files (a.wav, b.wav, c.wav)"
        juce::StringArray missing;                                      // the names still missing
        juce::String summary() const;
    };
    /** Looks for the missing audio files inside a folder (and its sub-folders): first by name (a same-named file with another length, rate or channel count
        is not it), then - for a file that was renamed - by what the project knows about it (length in samples, sample rate, channels, and bit depth for
        Fermata's own recordings), taking it only when exactly one file fits (the files of one take are told apart by the names Fermata wrote in their
        headers, their recording time, or the track name in the file name). A file the project uses as it is is never taken for a missing one.
        'progress' (optional) is told what is being looked at. Every place that used a file is pointed at the file found. The undo history is cleared
        (the relink is not an undo step). */
    RelinkReport relinkAudio (const juce::File& searchFolder, const std::function<void (const juce::String&, double)>& progress = {});
    /** 3.27.1: renames a take (TakeWindowDef::setLabel - its files on disk too) and points every edit piece, overdub, guide and waiting list that plays
        those files at their new names (the edits keep their own copies of the paths: they used to be left pointing at files that were gone).
        False when some file could not be renamed (everything that could be is). */
    bool renameTake (TakeWindowDef& w, const juce::Uuid& takeId, const juce::String& label);
    /** Removes the edit / take window from the project AND moves its file to the recycle bin. The audio recordings are not touched. The caller closes its windows first. */
    bool deleteEditAndFile (const juce::Uuid&);
    bool deleteTakeWindowAndFile (const juce::Uuid&);
private:
    /** Decides which window files a save writes (copies of those windows go into the job) and takes the windows out of root, leaving the list of
        files. 'next' is what windowFiles becomes and 'old' the files to tidy away once the project file is written, so a stop between the two leaves
        a folder that still opens. */
    void planWindowFiles (juce::var& root, SaveJob& job, std::map<juce::String, WindowFile>& next, std::vector<OldWindowFile>& old);
    static void tidyWindowFiles (std::vector<OldWindowFile>&, const juce::File& folder);     // deletes renamed windows' old files, keeps gone windows' in _removed
    std::vector<OldWindowFile> oldWindowFiles;             // waiting to be tidied away by the next save that gets as far as writing the project file
    juce::File planFolder;                                 // (3.91.0) while a backup save is prepared: the folder its files go to
    juce::String takeFileHash (const TakeWindowDef&, const juce::String& tracksHash) const;              // what WindowFile::hash holds
    juce::String editFileHash (const EditDef&, const juce::String& tracksHash, const juce::var& rootMixers, juce::var* mixerOut, juce::String* mixerHashOut = nullptr) const;  // (the edit's mixer var, from root, comes back too)
    /** 3.82.0: the mixer of every Edit also has a file of its own in Mixer Windows (the Edit's file still holds it, and that is the one read).
        What the project file listed for them when it was read (mixer id -> the file, and the mixer's fingerprint when it was written): filled by
        mergeWindowFiles, used and emptied by refreshWindowFileHashes. */
    struct EditMixerFileRead { juce::String rel, print; };
    std::map<juce::String, EditMixerFileRead> editMixerFilesRead;
    /** After a project is read: writes the Edits' mixer files that are missing or not in step with their Edit's file (a project saved before
        3.82.0, or by an older program since). Only those files; the project file is not touched. Never when readOnlyLoads. */
    void writeEditMixerFiles (juce::var& root);
    void refreshWindowFileHashes();                        // after load: the hashes of what was read, so the first save writes only what changes
    void mergeWindowFiles (juce::var& root);
    void forgetWindowFile (const juce::String& id);
public:
    void createDefaultDesign();
    /** What a NEW project starts with besides that (a new project or the blank one at start-up, not a project being read): one Ext Bus, "Main",
        ticked as the processing mixer's main output and sent to the driver's outputs 1-2. Returns it. */
    BusDef& addDefaultMainBus();

    /** A private, independent copy of the whole project (plug-ins re-created from their state) for offline rendering. With 'onlyMixers' (3.45.1), only
        the plug-ins of those mixers are started in the copy - the others keep theirs as saved, not running: a render runs only the mixers it renders
        through, and starting a plug-in can take many seconds on the main thread (a big reverb on every Edit's mixer made each preview render wait for
        all of them). */
    std::unique_ptr<Project> cloneForRender (double sampleRate, int maxBlock, const std::vector<juce::Uuid>& onlyMixers = {}, MixChoice mix = MixChoice::AsLoaded) const;
    /** The plug-ins that are running (not bypassed) in this project's mixer 'mixerId' but could not be started in 'copy' (a render copy made by
        cloneForRender): "<plug-in> on <strip>", one per slot. Empty: the copy has every one of them, and a render through it sounds like the mix. */
    juce::StringArray pluginsMissingFrom (const Project& copy, const juce::Uuid& mixerId) const;
    double restoreSampleRate = 48000.0; int restoreBlock = 512;    // used when plug-ins are re-created by fromVar()

    // ---- 4.2.26: an Edit's mixer starts its plug-ins the first time it is called on, not when the project is read (see MixerState::asleep)
    /** Set by the program before it reads a project: every Edit's mixer is read asleep. Off (as in a render copy, a test, fermata:Live): every
        mixer's plug-ins start as the project is read, as they always did. */
    bool lazyEditMixers = false;
    /** How many plug-ins of a mixer are kept as saved and not running: the ones wakeMixer would start (plus any that could not be started). */
    int waitingPlugins (const MixerState&) const;
    /** Starts the plug-ins of a mixer that is asleep, each from the description and the settings it was saved with (through insertFactory, at
        restoreSampleRate / restoreBlock, for its slot's layout). One that does not start stays in its slot as saved - "not loaded", as when a
        project is read. The mixer is awake afterwards, whatever started. If it was as last kept (windowsChangedSinceKept) it still is: starting
        its plug-ins is not a change. The caller rebuilds the engine's plan. Nothing happens to a mixer that is awake. */
    struct Woken { int started = 0, failed = 0; };
    Woken wakeMixer (MixerState&);

    /** The whole project as saved. withWindows false: without the take windows and edits (a save adds them as their own files: see planWindowFiles). */
    juce::var toVar (bool withWindows = true) const;
    void addWindowsToVar (juce::var& root) const;        // the "takeWindows" and "edits" arrays
    juce::var mixerToVar (const MixerState&) const;      // one mixer, as saved (levels, sends, plug-in states)
    juce::var editToVar (const EditDef&, bool withVersions = true) const;          // one edit, as saved (3.42.0: withVersions false leaves its frozen versions out - the undo history)
    juce::var takeWindowToVar (const TakeWindowDef&) const;   // one take window, as saved
    static juce::var editToVarIn (const EditDef&, const juce::File& base, bool withVersions = true);              // the same, with audio paths relative to 'base' (any thread)
    static juce::var takeWindowToVarIn (const TakeWindowDef&, const juce::File& base);
    bool fromVar (const juce::var&);

    // ---- undo: the last 30 states of the takes' details (bars, duds, names, positions, removed takes), the edits and the mastering ----
    //      Kept per window: every take window, every edit and the mastering list has its own snapshot (a hash of what the history looks at, and
    //      a plain copy of the window). After a change only the windows whose hash moved are copied, so the cost of a change is the size of the
    //      window it was made in, not of the project. An undo step holds the previous copies of the windows that changed together. (2.102: copies,
    //      not text - turning a big edit into text twice took a second, half a second after every change.)
    static constexpr int kUndoLevels = 30;
    enum class UndoKind { takeWindow, edit, mastering, takeMarks };      // (takeMarks, 4.2.10: only a take window's marks 1 / 2 changed)
    /** 4.2.10 (asked for on 7 December 2026: "I need the setting of mark 1 and mark 2 (or moving them, or removing them - any change to them)
        to be part of the undo and redo"): a take window's marks 1 / 2 - the take, the two times in it and the tracks marked. They are part of
        every take-window step, and a change to them alone is a step of its own (UndoKind::takeMarks) that holds only this: no copy of the
        window, and not counted against kUndoLevels - marks are set far more often than anything else is changed, and 30 of them must not push
        the last 30 real changes out of the history (kUndoMarkLevels bounds them). */
    struct TakeMarks
    {
        juce::Uuid take = juce::Uuid::null(); double in = -1.0, out = -1.0; std::vector<juce::Uuid> tracks;
        bool operator== (const TakeMarks& o) const { return take == o.take && in == o.in && out == o.out && tracks == o.tracks; }
    };
    static TakeMarks marksOf (const TakeWindowDef&);
    /** Puts marks back on a window as it is now: none when their take is no longer in it, and never past the take's end. */
    static void putMarks (TakeWindowDef&, const TakeMarks&);
    static constexpr int kUndoMarkLevels = 300;                             // steps of marks alone kept, beside the kUndoLevels others
    /** 3.47.0: where the things an undo does not cover - an edit's markers, comment flags, marks 1 / 2 and playhead - stood on its timeline. An
        operation that moves the music along (a piece put in or deleted) takes them with it, so an undo of it has to bring them back with the music:
        see restorePiece. ('set' false: an edit step from before, or not an edit.) */
    struct UndoTimes
    {
        std::map<juce::String, double> markers, feedback;                     // by the marker's id / the comment's key
        double fixIn = -1.0, fixOut = -1.0, playhead = 0.0;
        bool set = false;
    };
    static UndoTimes timesOf (const EditDef&);
    struct UndoPiece
    {
        UndoKind kind; juce::Uuid id; juce::String text;                      // text: the mastering list (and a window whose copy is not there)
        std::shared_ptr<const TakeWindowDef> take; std::shared_ptr<const EditDef> edit;     // the window as it was
        TakeMarks marks;                                                      // (4.2.10: a take window's marks as they were)
        UndoTimes before;                                                     // (an edit: where those things stood just before the change this step undoes)
    };
    struct UndoStep { std::vector<UndoPiece> pieces; };
    /** A window's state as of the last quiet moment: its hash and a plain copy of the window (the mastering list: its text). */
    struct UndoSnap
    {
        juce::uint64 hash = 0; juce::String text;
        std::shared_ptr<TakeWindowDef> takeCopy; std::shared_ptr<EditDef> editCopy;
        TakeMarks marks;                                     // (4.2.10: a take window's marks as of the last quiet moment - they are not in its hash)
        UndoTimes made, fresh;                               // (an edit: as they stood when this snapshot was made, and as of the last look since - a marker moved makes no new snapshot)
    };
    static UndoSnap snapOf (const TakeWindowDef&);       // the hash and a copy (about a millisecond for a big window)
    static UndoSnap snapOf (const EditDef&);
    static UndoPiece pieceOf (UndoKind, const juce::Uuid&, const UndoSnap&);
    UndoSnap masteringSnap() const;                      // the mastering list's hash and text
    std::vector<UndoStep> undoStack, redoStack;          // older / newer states
    bool takeStep (std::vector<UndoStep>& from, std::vector<UndoStep>& to, const juce::Uuid& liveTake);     // (undo and redo: Project.cpp)
    void trimUndo();                                     // (4.2.10: kUndoLevels steps, not counting those of marks alone)
    bool lastStepWasMarks = false;                       // (4.2.10: the step the last undo() or redo() took was of marks 1 / 2 alone - for the words on screen)
    std::map<juce::Uuid, UndoSnap> undoTakes, undoEdits; // the state of each window as of the last quiet moment
    UndoSnap undoMastering;
    bool undoPending = false; juce::uint32 undoDirtyAt = 0;
    /** What the history looks at, as a hash (cheap: no text is made) and as text. The hashes cover exactly the fields the texts hold: see the
        "undo hash" test, which changes every one of them. View state (playheads, cursors, marks, markers, hidden tracks) is in neither. */
    static juce::uint64 undoHash (const TakeWindowDef&);
    static juce::uint64 undoHash (const EditDef&);
    static juce::uint64 undoHash (const MasteringDef&);
    juce::String undoText (const TakeWindowDef&) const;
    juce::String undoText (const EditDef&) const;
    juce::String undoText (const MasteringDef&) const;
    /** The undo hash plus the view state that is saved with the window: what decides whether a window's file is written again (see planWindowFiles). */
    static juce::uint64 saveHash (const TakeWindowDef&);
    static juce::uint64 saveHash (const EditDef&);
    void undoReset();
    /** Call a few times a second: once changes have stopped for half a second the previous state is kept as an undo level (if anything undoable changed). */
    void undoTick (bool recording, bool force = false);
    /** The take window is snapshotted as it is now, without an undo step: for a change the person did not make and cannot undo - a take starting
        (AudioEngine::startRecording, which first ticks the pending changes into a step of their own). The next tick then sees no change in it (3.1.4). */
    void undoAbsorb (const juce::Uuid& takeWindowId);
    bool undo (const juce::Uuid& liveTake = juce::Uuid::null());     // false if there is nothing to undo; a take being recorded is never touched (3.27.1: null, not a random id, when none)
    bool redo (const juce::Uuid& liveTake = juce::Uuid::null());
    /** 4.2.24: puts the Trim window's copy of an edit ('work'; 'base': as it was taken) into the live edit - see Project.cpp and TrimCopy.h.
        Not a step by itself: the caller calls changed() and makes one. False when the edit has gone. */
    bool writeBackEdit (const EditDef& work, const EditDef& base);

    // ---- 3.19.0: "Save this window" - what the person last KEPT of each window, apart from what the automatic saves write ----
    // The automatic saves (and every save) write every window as it is, for safety. Over that, each take window, edit and mixer remembers the
    // state the person last asked to keep: a save they asked for (Project > Save, Save and close, Save and quit) keeps every window; Project >
    // Save this window keeps one. At quit the windows that changed since are listed, and an unticked one goes back to its kept state before the
    // last save (revertWindowToKept, which restores the way undo does: takes recorded since stay, and so does the view - marks, playhead, markers).
    // Not saved with the project: a project just opened is kept as loaded. A window made since the last keep has no entry and is never listed.
    MixerState* mixerById (const juce::Uuid& id) const;
    struct KeptWindow { UndoSnap snap; juce::var mix; juce::String mixHash; std::set<juce::String> mixParts; };   // a take window / edit: snap; a mixer: its mix
                                                                                    // snapshot (to go back to), mixKeepHash and the strips / buses / VCAs it covered
    /** 3.21.1: what "this mixer has changed since it was kept" compares (3.19.0 compared the whole snapshot, and every mixer with plug-ins or automation
        was listed at quit though nobody had touched it). The mixer's faders, gains, pans, mutes, solos, routing, sends, low cuts, VCAs and each plug-in's
        kind, bypass and automatable parameters - leaving out (1) whatever an automation lane of an edit writes into this mixer (playback moves it by
        itself) and (2) the plug-ins' saved states (many plug-ins rewrite those on their own: meters, analysis, a time stamp). Only the strips, buses and
        VCAs in 'only' are looked at (null: all, and their names go to 'partsOut'): one a new track or bus brings to every mixer is not a change of the mixer. */
    juce::String mixKeepHash (const MixerState&, const std::set<juce::String>* only = nullptr, std::set<juce::String>* partsOut = nullptr) const;
    std::map<juce::Uuid, KeptWindow> kept;
    void keepAllWindows();
    bool keepWindow (const juce::Uuid& id);              // false: no such window
    KeptWindow keptMixer (const MixerState&) const;
    struct ChangedWindow { juce::String kind, name; juce::Uuid id; };       // kind: "take", "edit" or "mixer"
    std::vector<ChangedWindow> windowsChangedSinceKept() const;
    /** Puts the window back as it was kept (see above). A mixer needs the engine's rate and block for its plug-ins. False: nothing kept for it, or it is gone. */
    bool revertWindowToKept (const juce::Uuid& id, const juce::Uuid& liveTake, double sampleRate, int maxBlock);
    int undoDepth() const { return (int) undoStack.size(); }
    int redoDepth() const { return (int) redoStack.size(); }

    /** Anything edited: take moved/renamed, preamp changed, recording finished... (listen on the Project itself) */
    /** Re-places every automation point on the audio it belongs to (the edits' pieces may have moved). Cheap; safe to call at any time. */
    void resolveAllAutomation() { for (auto& e : edits) if (e != nullptr && ! e->lanes.empty()) e->resolveAutomation(); }
    void refreshNormalisedGains() { for (auto& e : edits) if (e != nullptr) e->refreshNormalised(); }
    void commitAllJoins()   { for (auto& e : edits) if (e != nullptr) e->commitAllJoins(); }          // the pieces' edges sit at the edit points (see EditDef::commitJoin)
    void changed()          { commitAllJoins(); resolveAllAutomation(); refreshNormalisedGains(); dirty = true; backupDirty = true; undoPending = true; undoDirtyAt = juce::Time::getMillisecondCounter(); sendChangeMessage(); }
    /** Tracks / effects channels / mixers / inputs / outputs / names changed: UI must rebuild, engine must re-plan. */
    void structureChanged() { resolveAllAutomation(); dirty = true; backupDirty = true; undoPending = true; undoDirtyAt = juce::Time::getMillisecondCounter(); structure.sendChangeMessage(); sendChangeMessage(); }
    void markDirty() noexcept { dirty = true; backupDirty = true; }          // value tweaks (faders etc.) that need saving but no UI refresh
    /** A change that needs saving and is an undo step (the mastering list, which has its own hash), but tells no window: as markDirty, plus the undo
        tick (3.1.4: the mastering window's edits only called markDirty, so Ctrl+Z straight after one undid the step before it instead). */
    void markDirtyForUndo() noexcept { dirty = true; backupDirty = true; undoPending = true; undoDirtyAt = juce::Time::getMillisecondCounter(); }
    juce::ChangeBroadcaster structure;
    std::atomic<bool> dirty { false };
};
} // namespace td
