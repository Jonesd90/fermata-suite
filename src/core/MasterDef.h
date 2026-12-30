#pragma once
#include "Edit.h"

namespace td
{
/** The Mastering window's data: which edits go out, in what order, how, and the layout of the CD (DDP). Saved with the project. */

enum class MasterFormat { Wav = 0, Aiff, Flac, Ogg, Mp3 };
enum class DitherMode { Off = 0, Tpdf };

/** The tags of one file (or the album-wide defaults, for the fields that make sense there). */
struct MasterTags
{
    juce::String title, artist, album, albumArtist, composer, genre, year, comment, copyright, isrc;
    bool operator== (const MasterTags& o) const
    { return title == o.title && artist == o.artist && album == o.album && albumArtist == o.albumArtist && composer == o.composer
          && genre == o.genre && year == o.year && comment == o.comment && copyright == o.copyright && isrc == o.isrc; }
};

/** One edit in the Virtual Master list (the order of the list is the order of the files). */
struct MasterItem
{
    juce::Uuid   editId;
    bool         include = true;
    juce::String fileName;            // empty = the edit's name
    MasterTags   tags;                // per-file tags (empty fields fall back to the album tags)
    int          formVersion = 0;     // 3.52.0: the version of the edit its LISTENING COPY is made of ("Edit 2": 2). 0 = the newest, which is the edit as
                                      //         its window has it now. A frozen version is made from its own pieces, automation and mixer settings.
    /** 4.5.0 (asked for on 29 December 2026: "the start stop position of each track ... MUST be the EXACT same sample length of the stereo
        versions ... timing and positioning changes affect both the virtual master timings AND the Atmos exports. CD is totally separate"):
        silence BEFORE the first audio of this piece's file and AFTER its end (after the tail), in seconds - for the Virtual Master's file
        and the Atmos file of the piece alike, so the two stay the same length to the sample. Not the DDP: the disc has its own gaps.
        Both 0 unless set (0 .. kMaxPadSeconds). */
    double       padBeforeSeconds = 0.0, padAfterSeconds = 0.0;
    static constexpr double kMaxPadSeconds = 60.0;
    /** 4.5.0: this piece's level in its ATMOS file (dB, every channel alike; -24 .. +12). The stereo master has its own levels. */
    float        atmosGainDb = 0.0f;
    /** 4.8.0 (asked for on 29 December 2026: "see all the tracks at once with their relative levels and ... play them with no gaps between
        so I can hear the loudness and A/B the differences to make the clear decisions about loudness"): this piece's OWN LEVEL in every
        stereo file made of it - the Virtual Master's, the DDP's, the listening copies' - in dB (kMinLevelDb .. kMaxLevelDb; 0 unless set).
        A gain on the finished render, never part of the render (changing it re-renders nothing), on top of what "Set the level" gives:
          - no level set:  the file is the render with this gain;
          - per track:     the file reaches the target on its own, and then this is added (a piece at -2 ends 2 dB under the target);
          - per album:     the one gain is worked out with these levels in place (the loudest file, its level included, reaches the
                           target; the album is measured as the pieces will be).
        Not the Atmos file's (atmosGainDb is). Set on the Mastering window's Levels page (MasterLevels.h says what the files come to). */
    float        levelDb = 0.0f;
    static constexpr float kMinLevelDb = -24.0f, kMaxLevelDb = 12.0f;
};
/** 4.5.0: a pad as samples at a rate (the same sum everywhere, so every file of a piece gets the same number). */
inline juce::int64 padSamples (double seconds, double sampleRate) noexcept
{
    return seconds > 0.0 && sampleRate > 0.0 ? (juce::int64) std::llround (juce::jmin (seconds, MasterItem::kMaxPadSeconds) * sampleRate) : 0;
}

struct MasterExportSettings
{
    MasterFormat format = MasterFormat::Wav;
    double       sampleRate = 0.0;    // 0 = the sample rate of the edits
    int          bitDepth = 24;       // 16, 24, or 32 (= 32-bit float, WAV only)
    DitherMode   dither = DitherMode::Tpdf;     // used for 16 and 24 bit
    int          mp3Kbps = 320;       // constant bit rate; 0 = variable (see mp3Vbr)
    int          mp3Vbr = 2;          // LAME's V0 (best) .. V9; used when mp3Kbps == 0
    int          oggQuality = 6;      // index into the Ogg encoder's quality list
    int          flacLevel = 5;       // FLAC compression 0 (fastest, biggest) .. 8 (slowest, smallest). Always lossless
    int          extraFormats = 0;    // bit f set = also export every file as MasterFormat f in the same run (the chosen "format" is always made)
    bool         normalise = true;
    float        peakDb = -1.0f;
    bool         peakTogether = false;          // false: every file reaches the peak level on its own. true: one gain for all (the loudest reaches it)
    /** How the level is set when 'normalise' is on: 0 = the peak at peakDb (as always); 1 = EBU R 128 (-23 LUFS integrated, true peak no higher than
        -1 dBTP); 2 = your own target (targetLufs) with a true-peak ceiling (ceilingDbTp). 'peakTogether' then means per album (one gain, measured as one
        programme) rather than per track. A piece that cannot reach the target without its true peak going over the ceiling is put to the user before
        anything is written (see MasterJobSpec::loudnessDecision). */
    int          loudnessMode = 0;
    float        targetLufs = -16.0f, ceilingDbTp = -1.0f;
    static constexpr float kR128Lufs = -23.0f, kR128CeilingDbTp = -1.0f;
    float        wantedLufs() const noexcept    { return loudnessMode == 1 ? kR128Lufs : targetLufs; }
    float        wantedCeiling() const noexcept { return loudnessMode == 1 ? kR128CeilingDbTp : ceilingDbTp; }
    // the Listening copy tab's own levels (B: a reviewer's laptop wants a loudness, the masters want their peaks): the same choices
    bool         formNormalise = true; int formLoudnessMode = 0; float formPeakDb = -1.0f, formTargetLufs = -16.0f, formCeilingDbTp = -1.0f; bool formTogether = false;
    bool         numberFiles = true;            // "01 - name"
    bool         feedbackForm = false;          // also make a listening copy of every file: ONE .html with the recording inside, a waveform, play controls and a comment form
    int          formAudio = 0;                 // what goes inside it: 0 = WAV (full quality), 1 = FLAC (lossless, about half the size), 2 = MP3 (small; needs LAME)
    // the Listening copy tab (made on its own, without audio files): the audio inside the page
    double       formRate = 0.0;                // 0 = the sample rate of the edits (MP3: 48 kHz at most)
    int          formBits = 24;                 // 16 or 24 (WAV / FLAC)
    juce::String formFolder;                    // where the listening copies go (empty = the project's Mastered Audio / Listening copies folder)
    bool         formSingle = false;            // false = one listening copy per piece; true = all the pieces in ONE file (a list of pieces, played one after another)
    juce::String formName;                      // 4.2.24: the user's own name for that ONE file (empty: the album title, or the project's name, and " - listening copy")
    juce::String folder;
    MasterTags   album;               // album, albumArtist, genre, year, comment, copyright: the defaults for every file
};

// ----------------------------------------------------------------------------- the CD
constexpr int kIndexAuto = -2147483647 - 1;

struct DdpClip
{
    juce::Uuid   editId;
    bool         include = true;
    int          gapSectors = 150;    // silence BEFORE this track in 1/75 s (the track's pause / INDEX 00). The first track's is the lead-in, never less than 150 (2 s). Negative = it overlaps the track before (up to 20 s)
    juce::String title, performer, songwriter, composer, arranger, isrc;
    bool         preEmphasis = false, copyPermitted = false;
    int          index01Shift = 0;    // where the track's INDEX 01 (its PQ start) sits compared with where its audio starts, in sectors (negative = before the audio). Dragged on the timeline
    int          index00Shift = kIndexAuto;   // where its INDEX 00 sits (= the END of the previous track, SADiE style) compared with where its audio starts, in sectors; kIndexAuto = at the end of the previous audio. Never later than INDEX 01 (equal = no countdown, a continuous join). Dragged on the timeline
};

struct DdpDisc
{
    juce::String upc;                 // 13-digit UPC/EAN (the catalogue number on the disc)
    juce::String title, performer, songwriter, composer, arranger;
    int          languageCode = 9;    // CD-Text language code (9 = English)
    std::vector<DdpClip> clips;       // the order of the list is the order on the disc
    bool         normalise = false;
    float        peakDb = -0.3f;
    bool         peakTogether = true; // one gain for the whole disc keeps the balance between the tracks (what a mastering engineer normally wants)
    bool         makeZip = true, makeCue = true;
    juce::String folder;
    int          endPadSectors = 0;   // silence after the last track before the lead-out (the End of CD flag, dragged on the timeline)
};

/** 3.40.0: the Atmos tab - fermata's own Dolby Atmos master files (ADM BWF: AdmWriter.h). The pieces are the Virtual Master's list (included,
    in its order, with its names + " (Atmos)"). */
struct AtmosExportSettings
{
    std::vector<juce::Uuid> busIds;   // the surround buses written into every file, each as its own bed + objects, in this order
    bool         lfeLowPass = true;   // the LFE channels low-passed on export (the delivery spec: between 100 and 150 Hz). 4.9.0: and HEARD - the
    float        lfeHz = 120.0f;      // engine puts the same filter on the LFE speaker of an immersive mix's encoder bus (AudioEngine: lfeRoom)
    bool         dither = true;       // TPDF dither when the 32-bit float render is cut to 24 bits
    juce::String folder;              // where the files go (empty = the project's Mastered Audio / Atmos folder)
    static constexpr float kMinLfeHz = 40.0f, kMaxLfeHz = 250.0f;      // (4.9.0: was 100 .. 150 - the user's to change; 120 in every new project)
    /** 4.5.0 (the immersive mix, build 3). source: kFromMix - each piece's IMMERSIVE MIX, as one 7.1.2 bed and its objects (what feeds the
        mix's encoder bus: Project::atmosLayout); kFromBuses - the ticked surround buses, each as its own bed + fixed objects, as 3.40.0
        (a project saved by 3.40.0 with buses ticked opens so).
        writeDolby: Dolby's own settings in the file (the dbmd chunk: DolbyMetadata.h) - from the mix only.
        limit / ceilingDbTp: a true-peak limiter on each file: the same gain on every channel, worked out on the file's 5.1 re-render, so
        that re-render never passes the ceiling (Apple and Dolby: -1 dBTP on the 5.1 re-render).
        stereoPreview: each piece's stereo downmix (Dolby's, by the mix's own downmix settings) written beside its Atmos file - the same
        length to the sample - to listen to what the file gives in stereo. */
    static constexpr int kFromMix = 0, kFromBuses = 1;
    int          source = kFromMix;
    bool         writeDolby = true;
    bool         limit = false;
    float        ceilingDbTp = -1.0f;
    bool         stereoPreview = false;
    static constexpr float kMinCeiling = -6.0f, kMaxCeiling = 0.0f, kMinGainDb = -24.0f, kMaxGainDb = 12.0f;
};

struct MasteringDef
{
    std::vector<MasterItem> items;
    MasterExportSettings    vm;
    DdpDisc                 ddp;
    AtmosExportSettings     atmos;                             // 3.40.0
    juce::Uuid              mixerId = juce::Uuid::null();     // what is rendered: null = the processing mixer ...
    juce::Uuid              sourceId = juce::Uuid::null();    // ... and its first Ext bus
    double                  tailSeconds = 0.0;                // extra time after the last audio (reverb tails)
    /** 3.83.0, "Give plug-ins time to prepare" (asked for on 29 November 2026): a render waits until its plug-ins have been running this long
        before it renders through them (Bouncer::render: the opening of the piece is run through them meanwhile, and not kept). For every
        render of the project that goes through plug-ins, not only the Mastering window's. Off unless ticked; saved as "prepare" (only when on)
        and "prepareSeconds" (only when not 5). */
    bool                    prepareOn = false;
    int                     prepareSeconds = 5;               // 5, 10, 15 or 20 in the window
    std::vector<juce::Uuid> stemIds;                          // 3.26.0: Int / Ext buses also exported by the Virtual Master, each as its own stereo file per piece (stems)
    int                     view = 0;                         // 0 = Virtual Master, 1 = DDP builder, 2 = Listening copy, 3 = Atmos (3.40.0)
    juce::Uuid              selectedItem = juce::Uuid::null(), selectedClip = juce::Uuid::null();

    /** Adds edits that are new, drops the ones that are gone (keeps order and settings of the rest). */
    void sync (const std::vector<std::unique_ptr<EditDef>>& edits);
    MasterItem* findItem (const juce::Uuid& id) { for (auto& i : items) if (i.editId == id) return &i; return nullptr; }
    DdpClip* findClip (const juce::Uuid& id) { for (auto& c : ddp.clips) if (c.editId == id) return &c; return nullptr; }

    juce::var toVar() const;
    void fromVar (const juce::var&);
};

// ----------------------------------------------------------------------------- helpers
constexpr int kSamplesPerSector = 588;             // 44100 / 75
constexpr int kBytesPerSector = 2352;
constexpr int kMaxOverlapSectors = 75 * 20;          // a track may start up to 20 s before the end of the one before it (the two are mixed together)
constexpr int kMaxCdSectors = 359775;               // 79:57, what an 80-minute disc holds

/** The length of the file the Mastering window makes of this edit, in samples at the edit's own rate: first audio to last audio, plus the tail. */
juce::int64 masterLengthSamples (const EditDef&, double tailSeconds);
/** The same at a new sample rate (what the resampler produces). */
juce::int64 convertedLength (juce::int64 samples, double fromRate, double toRate);

// ----------------------------------------------------------------------------- the PQ list
struct PqTrack
{
    int          clipIndex = 0;       // index into DdpDisc::clips
    juce::Uuid   editId;
    int          number = 1;          // 1..99
    juce::int64  frames = 0;          // the audio, in 44.1 kHz samples
    int          lengthSectors = 0;   // the audio rounded UP to whole sectors
    int          index00 = -1;        // absolute sector of INDEX 00 = where the previous track ENDS and the countdown to this one begins (-1 = none: INDEX 00 and 01 are at the same place)
    int          index01 = 0;         // absolute sector where the track starts as the PQ code says (INDEX 01); 150 = 00:02:00
    int          audioStart = 0;      // absolute sector where its audio really begins (the same as index01 unless the flag was moved)
    int          endSector = 0;       // first sector after the audio
    int          gapSectors = 0;      // the pause before it
};
struct PqLayout
{
    std::vector<PqTrack> tracks;
    int leadOut = 150;                // absolute sector of the lead-out
    juce::StringArray warnings;       // things that break the Red Book rules or will not fit
};

/** Auto PQ: where every track starts and where its pause begins, from the order and the gaps. 'frames' = the 44.1 kHz length of each clip of disc.clips
    (a clip that is not included is ignored). Because the layout is built from gaps and lengths, changing the length of an edit moves everything after it
    and every gap stays as it was. */
PqLayout computePq (const DdpDisc& disc, const std::vector<juce::int64>& frames);

inline juce::String sectorsToMsf (int sectors)
{
    const int m = sectors / (75 * 60), s = (sectors / 75) % 60, f = sectors % 75;
    return juce::String (m).paddedLeft ('0', 2) + ":" + juce::String (s).paddedLeft ('0', 2) + ":" + juce::String (f).paddedLeft ('0', 2);
}
inline int sectorsFromSeconds (double seconds) { return juce::jmax (0, (int) std::llround (seconds * 75.0)); }

bool isValidUpc (const juce::String& upc);          // 13 digits with a correct EAN check digit (empty = fine, there is none)
bool isValidIsrc (const juce::String& isrc);        // CC-XXX-YY-NNNNN, dashes optional (empty = fine)
juce::String compactIsrc (const juce::String& isrc);   // no dashes, upper case
juce::String toLatin1Text (const juce::String&);    // what CD-Text can hold: ISO 8859-1, anything else becomes '?'

} // namespace td
