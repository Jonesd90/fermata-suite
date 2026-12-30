#pragma once
#include "AudioOps.h"
#include <map>
#include <set>
#include <vector>

namespace td
{
/** One audio file chosen for import, as found on disk. */
struct ImportSource
{
    juce::File   file;
    int          channels = 0;
    juce::int64  length = 0;
    double       sampleRate = 0.0;
    bool         floatData = false;
    juce::Time   modified;
    juce::Time   recorded;                   // 4.7.0: when the recording began, from a Broadcast Wave file's own date and time (0 = it does not say)
    juce::StringArray channelNames;          // from the iXML chunk of a polyphonic WAV (may be empty)
};

/** One track's audio inside an imported take: a whole mono / stereo file, or one channel of a polyphonic file. */
struct ImportPart
{
    int          source = 0;                 // index into ImportPlan::sources
    int          channel = -1;               // -1 = the whole file, otherwise this channel of a polyphonic file
    juce::String trackKey;                   // what ties the same track together in different takes
    juce::String trackName;
    int          trackChannels = 1;          // 1 = mono track, 2 = stereo track
    int          source2 = -1;               // >= 0: a stereo track made from two mono files: 'source' is the left one, this is the right one
    /** 3.57.0: source2 == kOneSide: a stereo track of which this take has only one side - 'source' (a mono file) on the side 'sourceRight' says,
        silence on the other (an import laid out like another take window, when one mic of a stereo pair has no file in a take). */
    static constexpr int kOneSide = -2;
    bool         sourceRight = false;
    bool joined() const noexcept { return source2 >= 0 || source2 == kOneSide; }
};

struct ImportTake
{
    int          number = 0;                 // the take number found in the file names (0 = none)
    juce::String piece;                      // the piece named in the file names ("LV01 - Gravity"); empty when the names do not say
    juce::int64  length = 0;
    double       sampleRate = 0.0;
    juce::Time   modified;
    std::vector<ImportPart> parts;
};

struct ImportTrack { juce::String key, name; int channels = 1; };

/** The result of looking at a pile of files: which belong together as a take, and which track each is. */
struct ImportPlan
{
    std::vector<ImportSource> sources;
    std::vector<ImportTake>   takes;         // in the order they will be placed (take 1 first)
    std::vector<ImportTrack>  tracks;        // in the order they will appear
    juce::StringArray         notes;         // things the person should know (skipped files, mixed sample rates ...)
    juce::String              readAs;        // how the names were read: "SADiE", "Pyramix", "Pro Tools", "file lengths" (shown in the import window)
};

/** How the file names are to be read. Auto tries them all (SADiE, then Pyramix, then the take number Pro Tools-style, then the lengths); the others
    use that one way only (the import window's "Recorded with" choice, for when Auto guesses wrong). */
enum class ImportNaming { Auto, Pyramix, ProTools, Sadie, ByLength };

/** 3.28.1: "Use the existing audio tracks": import track key -> the index of the project track it goes on, in order - the n-th mono import track on the
    project's n-th mono track, stereo likewise ('projectChannels' = each project track's channel count, in the project's order). An import track with
    no project track of its kind left is not in the map (it gets a new track). The file names play no part. */
inline std::map<juce::String, int> existingTrackIndices (const std::vector<int>& projectChannels, const ImportPlan& plan)
{
    std::map<juce::String, int> onto;
    size_t nextMono = 0, nextStereo = 0;
    for (auto& tr : plan.tracks)
    {
        size_t& next = tr.channels == 2 ? nextStereo : nextMono;
        while (next < projectChannels.size() && projectChannels[next] != tr.channels) ++next;
        if (next >= projectChannels.size()) continue;
        onto[tr.key] = (int) next++;
    }
    return onto;
}

/** Looks at the files (header information only) and groups them. Pure logic: no files are read beyond what 'sources' already holds. */
ImportPlan buildImportPlan (std::vector<ImportSource> sources, ImportNaming naming = ImportNaming::Auto);

/** True when some mono files are the left / right halves of a pair ('Piano-L' and 'Piano-R', 'Piano L' and 'Piano R', 'Piano4099L' and 'Piano4099R', 'L' and 'R' ...) in the same take.
    With numbers = true, names ending in 1 and 2 ('Mic 1' and 'Mic 2') count as a pair too. */
bool hasStereoPairs (const ImportPlan&, bool numbers = false);

/** 4.7.0 (asked for on 29 December 2026: "intelligently see which, based on when they were recorded, naming policy and track lengths, be able to
    sort them into different pieces and create Take Windows automatically"): the takes of a plan sorted into pieces when the file names do not
    name them. Three plain signs, in this order, each said in 'reasons' so that the person can see why a piece begins where it does:
      1. a break - the next take began 'breakMinutes' or more after the one before it ended (0: breaks are not used);
      2. a take much longer than any take of the piece so far (more than one and a half times the longest, which is 20 s or more, and itself a
         minute or more): a take cannot be longer than its piece;
      3. other tracks - fewer than half of the take's tracks are tracks of the piece's first take, or the other way round.
    When a take began: its Broadcast Wave date and time when the file has one, else when the file was last written less its own length. The
    times are used only when they make sense as a session (timesUsable): most takes begin after the one before them ended - files copied in
    one go all carry the copy's time, and then the takes stay in the plan's own order and only signs 2 and 3 are used.
    What it cannot see: two pieces recorded straight after each other with takes of like length. The break is the person's to set. Pure. */
struct PieceGuess
{
    std::vector<int> order;                  // the plan's takes in the order they were recorded (indices into ImportPlan::takes)
    std::vector<int> pieceOf;                // for each of those, in that order: its piece (0, 1, 2 ...)
    juce::StringArray reasons;               // one per piece: why it begins there ("" for the first)
    bool timesUsable = false;
    int pieces() const noexcept { return reasons.size(); }
};
PieceGuess guessPieces (const ImportPlan&, double breakMinutes = 5.0);
/** Gives the plan's takes those pieces - named 'stem' + " 1", " 2" ... - and puts them in that order (each piece's takes together). */
void applyPieceGuess (ImportPlan&, const PieceGuess&, const juce::String& stem = "Piece");

/** One left / right pair that could become a stereo track: 'key' (lower case base name, "" for a bare L / R) identifies it in joinStereoPairs. */
struct StereoPairCandidate { juce::String key, name, leftName, rightName; };
/** Every pair that could be joined, in the order of the tracks. */
std::vector<StereoPairCandidate> stereoPairCandidates (const ImportPlan&, bool numbers = false);

/** A copy of the plan in which the pairs are one stereo track each (the copy step writes one stereo file from the two mono files).
    joinOnly: only the pairs whose key is in this set are joined (nullptr = every pair); the others stay two mono tracks. */
ImportPlan joinStereoPairs (const ImportPlan&, bool numbers = false, const std::set<juce::String>* joinOnly = nullptr);

/** Reads the header information of the files. Files that cannot be read are listed in 'problems'. */
/** progress (may be empty) is called before each file with (files done, all files); returning false stops (what was read so far is returned). Any thread. */
std::vector<ImportSource> inspectFiles (juce::AudioFormatManager&, const juce::Array<juce::File>&, juce::StringArray& problems,
                                        const std::function<bool (int done, int total)>& progress = {});

/** The track names of a polyphonic WAV from its iXML chunk (channel order); empty if there are none. */
juce::StringArray readIXmlTrackNames (const juce::File&, int channels);

/** Copies the audio of every take into 'folder' as 24-bit WAV files (mono / stereo files, or one file per channel of a polyphonic file).
    files[takeIndex][partIndex] receives the new files. Runs on a job thread. Returns an error text ("" = fine).
    With linkOriginals, a whole mono / stereo file is not copied: its own path is used (joined stereo pairs and the channels of polyphonic files still have to be written). */
juce::String copyImportFiles (juce::AudioFormatManager&, const ImportPlan&, const juce::File& folder, const juce::String& label,
                              const std::vector<int>& takeNumbers, std::vector<std::vector<juce::File>>& files, AudioJob*, bool linkOriginals = false);
} // namespace td
