#pragma once
#include <set>
#include "Project.h"
#include <functional>
#include <mutex>

namespace td
{
/** A change of level of one file: from timeline sample 'at' the gain glides (over 'ramp' samples, 0 = instantly) from 'from' to 'to'. */
struct GainStep { juce::int64 at = 0, ramp = 0; float from = 1.0f, to = 1.0f; };

class PlaybackSession;

/** The automation of an edit, ready for the audio thread: each lane points straight at the control it moves.

    Delay compensation: a plug-in that holds the sound back (look-ahead, linear phase) makes the sound reaching every control after it late by
    that much (the engine lines all paths up again at the outputs). So each lane is read that many samples EARLIER: 'lat' points at the figure
    the engine keeps for the place where the control acts (InsertSlot / SendState / StripState / BusState / VcaState autoLat...), and a move
    drawn under a note lands on that note. Without it, a fader behind a 50 ms look-ahead moved 50 ms early. */
struct AutomationPlan
{
    /** A channel a VCA lane controls: it gets the VCA's value read at its OWN lateness (channels under one VCA can be late by different amounts). */
    struct VcaMember { Param* db = nullptr; std::atomic<juce::uint32>* mask = nullptr; const std::atomic<int>* lat = nullptr; };
    /** Either 'target' (fader, pan, send level) or 'slot' + 'paramIndex' (a plug-in parameter, sent when it changes, and again in each of the first 'refresh' blocks of
        a play, so a plug-in that missed or ignored the first one (it was busy, or still settling as the transport started) is still told where the lane stands). */
    struct Item { Param* target = nullptr; InsertSlot* slot = nullptr; int paramIndex = 0; int steps = 0; mutable float lastSent = -1.0f; mutable int refresh = 24; AutoLane lane;    // steps: the plug-in parameter is a switch / selector with this many positions (0 = smooth)
                  const std::atomic<int>* lat = nullptr;
                  SendState* send = nullptr;                    // a send-level lane: its send (held in the plan while this plays: begin / end)
                  juce::uint32 vcaBit = 0; std::vector<VcaMember> members; };     // a VCA lane: its bit, and the channels it controls
    std::vector<Item> items;
    /** Sets every automated control to its value for the sound now passing it. t = the timeline sample now going in; with 'ps' (playback) the
        place 'lat' samples back is asked of the session, so a loop going round is followed. Allocation-free. */
    void apply (juce::int64 t, const PlaybackSession* ps = nullptr) const noexcept;
    /** Message thread, before it plays: marks the sends it moves (SendState::autoHeld). True if any: the engine's plan must then be rebuilt. */
    bool begin() const noexcept;
    /** Message thread, once the audio thread has stopped applying it: the channels go back to their VCAs' own faders, the sends are released.
        True if any send was held (rebuild the plan). */
    bool end() const noexcept;
};
/** Builds the automation plan of an Edit, aimed at the mixers' controls: a lane that names no mixer drives the Edit's own mixer (onProcessingMixer: the processing
    mixer instead). Null when the Edit has no automation, or nothing in it can play (lanes whose track or mixer is gone are left out; a Pan lane only drives
    mono tracks). Whether the lanes are shown makes no difference: what is written plays. */
std::shared_ptr<AutomationPlan> automationPlanFor (Project&, const EditDef&, bool onProcessingMixer = false, const juce::Uuid& unassignedMixer = juce::Uuid::null());

/** 3.27.0: keeps EditDef::autoBefore. A lane that has just got points has its control's value remembered (it is not driven yet: call this before a plan with the
    new lane plays). A remembered control whose lane has no points any more (deleted, or taken away by Ctrl+Z) is put back to that value and forgotten - only when
    canRestore (nothing drives it any more: while the edit plays, once the plan without the lane has taken over); otherwise 'pending' says to try again later.
    'changed': autoBefore changed or a control was put back (the project needs saving). Message thread. */
struct AutoHoldResult { bool changed = false, pending = false; };
AutoHoldResult holdAutomatedControls (Project&, EditDef&, bool canRestore, const std::function<bool (const AutomationPlan::Item&)>& stillDriven = {});   // stillDriven (3.27.1): a control another play drives right now is left for later (pending)

/** One stretch of one file placed on the playback timeline. */
struct PlaySegment
{
    int          trackIndex = 0;             // index into Project::tracks
    juce::File   file;
    double       rate = 0.0;                 // the file's sample rate as the project knows it (0 = not known): checked before playing, without opening the file
    juce::int64  srcOffset = 0;              // file sample = timeline sample + srcOffset
    juce::int64  begin = 0, end = 0;         // audible span on the timeline [begin, end)
    juce::int64  fadeInStart = 0,  fadeInLen = 0;     // len 0 = no fade
    juce::int64  fadeOutStart = 0, fadeOutLen = 0;
    FadeCurve    inCurve = FadeCurve::EqualPower, outCurve = FadeCurve::EqualPower;
    std::vector<GainStep> gainSteps;                  // the piece's own volume changes, sorted by 'at' (none = unity)
    std::vector<AreaGain> areaGains;                  // 3.50.0: the edit's volume areas over this stretch of this track (VolumeArea): each multiplies what the steps give
    bool hasGain() const noexcept { return ! gainSteps.empty() || ! areaGains.empty(); }
    /** 3.68.0: > 0 - the camera's sound of a video clip (cameraSoundSegments makes these, nothing else): a file at ITS OWN sample rate (this),
        read through a rate converter as two channels at the session's rate - mono on both sides; cameraSkip, a channel that carries timecode,
        left out. srcOffset then counts the SESSION's samples and 'rate' stays 0. A file that is not there is silence, never a reason not to play. */
    double       cameraRate = 0.0;
    int          cameraSkip = -1;

    /** The gain the piece's steps and the edit's areas give at timeline sample t. */
    float gainAt (juce::int64 t) const noexcept
    {
        float g = 1.0f;
        for (auto& st : gainSteps)
        {
            if (t < st.at) break;
            g = (st.ramp > 0 && t < st.at + st.ramp) ? st.from + (st.to - st.from) * (float) (t - st.at) / (float) st.ramp : st.to;
        }
        for (auto& a : areaGains) g *= a.at (t);
        return g;
    }
};

/** fermata 4.2.29 (asked for on 20 December 2026: "if I press play on the pop up box where you type in the gain amount and it is playing back,
    changing the gain changes the gain in real time as it's playing ... I'd like it to track any changes live"): ONE volume change of an edit
    (VolumeArea) being altered while the edit plays. A session reads seconds ahead, and what it reads already has the change in it as it was when
    the play began (PlaySegment::areaGains). For each track the change is on, then or now, this holds what it gave then ('was') and what it gives
    now ('now'); the audio thread multiplies what it hands over by now / was, at each sample's own place on the timeline - so the change is heard
    within one audio block. A track the change had silenced (Off) when the play began cannot be brought back this way (nothing of it was read):
    areaFixFor says so, and the play is started again from where it is instead. Made on the message thread, then never changed. */
struct AreaFix
{
    struct Track { bool hadWas = false, hasNow = false; AreaGain was, now; };
    std::vector<int> slot;                       // by track index (Project::tracks): its entry in 'tracks', -1 = left alone
    std::vector<Track> tracks;
    juce::uint64 gen = 0;                        // (PlaybackSession::setAreaFix numbers them)
    static constexpr float kMost = 1.0e4f;       // (+80 dB: never more)
    bool touches (int ti) const noexcept { return juce::isPositiveAndBelow (ti, (int) slot.size()) && slot[(size_t) ti] >= 0; }
    /** The factor for track 'ti' at timeline sample t: 1 where this fix leaves it alone. Allocation-free. */
    float factor (int ti, juce::int64 t) const noexcept
    {
        if (! touches (ti)) return 1.0f;
        const auto& k = tracks[(size_t) slot[(size_t) ti]];
        const float w = k.hadWas ? k.was.at (t) : 1.0f, n = k.hasNow ? k.now.at (t) : 1.0f;
        if (w <= 1.0e-9f) return 1.0f;           // (silent when it was read: nothing to bring back)
        return juce::jmin (kMost, n / w);
    }
};
/** The fix for a volume change that was 'was' when the play began (null: it was not there) and is 'now' (null: taken away), on the
    project's tracks. Null when it changes nothing. 'playAgain': set when the fix cannot do it - a track it silenced then sounds now. */
std::shared_ptr<AreaFix> areaFixFor (const Project&, const VolumeArea* was, const VolumeArea* now, double rate, bool& playAgain);

/** fermata 4.2.24: a stretch of the timeline held in memory - every track that has sound in it - which a session plays forwards and backwards
    at any speed (PlaybackSession::setShuttle; the dial is ui/ShuttleDial.h, its arithmetic Shuttle.h).

    A session streams from the disk in one direction, seconds ahead, which is right for playing and useless for a dial that is turned back and
    forth: what the hand asks for must be heard within a block. So the stretch the dial may move in is read into memory once, by the session's
    thread, outwards from where the dial was taken hold of (the first sound is there after one read), and the audio thread reads it at whatever
    speed is asked, with nothing between it and the disk. The memory outlives the session - the window that owns the dial keeps it - so taking
    hold of the dial again costs no reading at all.

    Made on the message thread (make); read into by ONE session's thread at a time ('loader' says whose turn it is: a session started while
    the one before is still being taken down takes over); read by the audio thread, only inside [lo, hi). */
struct ShuttleAudio
{
    juce::int64 start = 0, length = 0;                                    // on the timeline, in samples
    std::vector<std::vector<juce::HeapBlock<float>>> tracks;              // [track][channel][length]; a track with no sound in the stretch has no channels
    std::atomic<juce::int64> lo { 0 }, hi { 0 };                          // what has been read: [lo, hi) of 0 .. length (hi <= lo: nothing yet)
    std::atomic<int> loader { 0 };                                        // the session whose thread reads now (each takes the next number)
    std::mutex loading;                                                   // held by the thread that reads
    bool whole() const noexcept { return length > 0 && lo.load() <= 0 && hi.load() >= length; }

    /** How many channels the stretch [a, b) needs: those of every track one of the segments sounds on in it. */
    static int channelsIn (const std::vector<int>& channelCounts, const std::vector<PlaySegment>& segs, juce::int64 a, juce::int64 b)
    {
        int n = 0;
        for (size_t t = 0; t < channelCounts.size(); ++t)
            for (auto& sg : segs)
                if (sg.trackIndex == (int) t && sg.begin < b && sg.end > a) { n += juce::jlimit (1, kMaxTrackChannels, channelCounts[t]); break; }
        return n;
    }
    /** [a, b) made no longer than 'budgetBytes' of memory allows, keeping 'at' inside it (as near its middle as the two ends let it be). */
    static void fit (const std::vector<int>& channelCounts, const std::vector<PlaySegment>& segs, juce::int64& a, juce::int64& b, juce::int64 at, juce::int64 budgetBytes)
    {
        const int ch = channelsIn (channelCounts, segs, a, b);
        if (ch <= 0 || b <= a) return;
        const juce::int64 most = juce::jmax ((juce::int64) 1, budgetBytes / ((juce::int64) sizeof (float) * ch));
        if (b - a <= most) return;
        juce::int64 na = juce::jlimit (a, b - most, at - most / 2);
        a = na; b = na + most;
    }
    /** The room for [a, b): nothing is read yet. Null when it is empty. */
    static std::shared_ptr<ShuttleAudio> make (const std::vector<int>& channelCounts, const std::vector<PlaySegment>& segs, juce::int64 a, juce::int64 b)
    {
        if (b <= a) return nullptr;
        auto s = std::make_shared<ShuttleAudio>();
        s->start = a; s->length = b - a;
        s->tracks.resize (channelCounts.size());
        for (size_t t = 0; t < channelCounts.size(); ++t)
            for (auto& sg : segs)
                if (sg.trackIndex == (int) t && sg.begin < b && sg.end > a)
                {
                    const int ch = juce::jlimit (1, kMaxTrackChannels, channelCounts[t]);
                    for (int c = 0; c < ch; ++c) s->tracks[t].emplace_back ((size_t) s->length);        // (not cleared: only what has been read is ever played)
                    break;
                }
        return s;
    }
};

/** fermata 4.8.0 (asked for on 29 December 2026: "being able to play them with no gaps between so I can hear the loudness and A/B the
    differences to make the clear decisions about loudness. At the moment switching between them is a bit long"): GAPLESS A/B between
    finished stereo files - the Mastering window's Levels page. The files lie back to back on the plan's own timeline (piece i is
    [begin, begin + frames)); a session given this plan (PlaybackSession::setAb) plays along it, and

      - jump (t): the sound carries on from timeline sample t WITHOUT stopping. The reader fills a second ring from there while the
        first goes on being heard; once the first moments are in it the audio thread crosses from the one to the other over 20 ms
        (equal power). So a click on another piece is heard a few hundredths of a second later, with no silence between and no click.
        A jump asked for while one is being made ready replaces it;
      - setGain (piece, g): that piece's level, heard within one audio block (it glides over a few ms) - never read in with the
        audio, so what is in the rings does not have to be read again.

    Made on the message thread and shared with the session (which keeps it alive); pieces never change afterwards. */
struct AbPlan
{
    struct Piece { juce::int64 begin = 0, frames = 0; };
    std::vector<Piece> pieces;

    explicit AbPlan (const std::vector<juce::int64>& framesOfEach)
        : gains (new std::atomic<float>[juce::jmax ((size_t) 1, framesOfEach.size())])
    {
        juce::int64 at = 0;
        for (size_t i = 0; i < framesOfEach.size(); ++i)
        {
            const auto n = juce::jmax ((juce::int64) 0, framesOfEach[i]);
            pieces.push_back ({ at, n }); at += n;
            gains[i].store (1.0f);
        }
        if (framesOfEach.empty()) gains[0].store (1.0f);
        total = at;
    }
    juce::int64 length() const noexcept { return total; }
    /** The piece timeline sample t is in (the last one from its end on; -1 when there are none). Allocation-free. */
    int pieceAt (juce::int64 t) const noexcept
    {
        int lo = 0, hi = (int) pieces.size() - 1;
        if (hi < 0) return -1;
        while (lo < hi) { const int mid = (lo + hi + 1) / 2; if (pieces[(size_t) mid].begin <= t) lo = mid; else hi = mid - 1; }
        while (lo + 1 < (int) pieces.size() && pieces[(size_t) lo].frames <= 0) ++lo;        // (an empty piece is nowhere)
        return lo;
    }
    /** Any thread: piece i's level (a plain factor). */
    void setGain (int i, float g) noexcept { if (juce::isPositiveAndBelow (i, (int) pieces.size())) gains[(size_t) i].store (juce::jlimit (0.0f, 16.0f, g), std::memory_order_relaxed); }
    float gain (int i) const noexcept { return juce::isPositiveAndBelow (i, (int) pieces.size()) ? gains[(size_t) i].load (std::memory_order_relaxed) : 1.0f; }
    /** Message thread: carry on from timeline sample t (kept inside the plan). */
    void jump (juce::int64 t) noexcept
    {
        jumpTarget.store (juce::jlimit ((juce::int64) 0, juce::jmax ((juce::int64) 0, total - 1), t), std::memory_order_relaxed);
        jumpSeq.fetch_add (1, std::memory_order_release);
    }
    /** Any thread: the timeline sample of the sound being handed to the driver now (after a jump: the new place as soon as the crossing begins). */
    juce::int64 now() const noexcept { return nowAt.load (std::memory_order_relaxed); }
    /** How many jumps have been heard (the crossing begun). */
    juce::uint32 jumpsHeard() const noexcept { return heard.load (std::memory_order_relaxed); }

private:
    friend class PlaybackSession;
    std::unique_ptr<std::atomic<float>[]> gains;
    juce::int64 total = 0;
    std::atomic<juce::int64> jumpTarget { 0 }, nowAt { 0 };
    std::atomic<juce::uint32> jumpSeq { 0 }, heard { 0 };
};

/** Streams audio from disk (on a background thread, crossfades and all) so the audio thread only copies.
    The engine feeds the result to the mixers in place of the live inputs while it plays. */
class PlaybackSession : private juce::Thread
{
public:
    PlaybackSession (std::vector<int> trackChannelCounts, std::vector<PlaySegment> segments,
                     juce::int64 startPosition, juce::int64 endPosition, double sampleRate, int maxBlock);
    ~PlaybackSession() override;

    /** Gets the files ready (they are opened by the disk thread as the play reaches them). Returns an error message or an empty string. */
    juce::String open();
    /** Starts the disk thread. waitForPreload: waits (at most 3 s) until the first second or so has been read, then returns (the tests, and
        whatever must have sound at once). Without it (Play in the program's windows, 2.102) it returns at once: until the reader has the first
        moments ready (primeSamples, about a third of a second) the session gives silence and its position stays at the start - so the playhead
        waits for the sound - and then it plays. Pressing Play never holds up the screen, whatever the disk is doing. */
    void start (bool waitForPreload = true);
    /** True once the session has enough read to play (at once after a start that waited). Any thread. */
    bool isPrimed() const noexcept { return primed.load (std::memory_order_acquire); }
    /** Milliseconds from start() to the first sound (0 until it has started). Any thread. */
    double msToFirstSound() const noexcept { return firstSoundMs.load(); }

    /** Automation applied while this plays (an edit's lanes); null = none. Set before the session is started; afterwards only the message thread touches it
        (AudioEngine::replaceAutomation puts a newer plan here while it plays). */
    std::shared_ptr<const AutomationPlan> automation;
    /** 3.26.0: the plan the audio thread applies in each block (set from 'automation' as the play starts, and by AudioEngine::replaceAutomation). */
    std::atomic<const AutomationPlan*> autoNow { nullptr };
    /** 3.26.0: an edit being played as such (not its guide): a change to its automation is heard at once (AppContext::followAutomation). */
    bool followsAutomation = false;
    /** The Edit being played (null = a take, a clip or something else): it plays through that Edit's own mixer, and only that one. */
    juce::Uuid editId = juce::Uuid::null();
    /** 4.2.29: from the next audio block the sound is put right by 'fix' (AreaFix: a volume change altered while it plays), gliding over
        15 ms from the one before. Null: none (as it was read). Message thread; the session keeps what the audio thread may still use. */
    void setAreaFix (std::shared_ptr<AreaFix> fix);
    /** >= 0: this session is a finished stereo mix (track 0, two channels). It goes straight to the driver outputs directOut and directOut + 1, at unity,
        without passing any mixer (the Mastering window's play of the renders). */
    int directOut = -1;
    /** 3.68.0: >= 0: this track - one beyond the project's own, two channels - is the camera's sound of the edit's video (cameraSoundSegments). No
        mixer gets it: the engine adds it to the outputs the edit is heard on, after the mixers, at monitorGain - heard for checking the picture's
        sync by ear, never recorded, and never in a bounce or an export (their segments have none). Set before the session is started. */
    int monitorTrack = -1;
    std::atomic<float> monitorGain { 0.0f };          // any thread: 0 = not heard (the Sound key of the video lane); a change glides over a block
    float monitorGainNow = 0.0f;                      // audio thread: the gain the last block ended on

    // ---- 4.2.24: the shuttle (see ShuttleAudio) ----
    /** Before start(): this session plays 'audio' - made for exactly this session's stretch [start, end) - from memory, at the speed
        setShuttleSpeed gives, forwards or backwards, beginning at timeline sample 'at' and standing still until a speed is set. Its thread
        reads the stretch into the memory, outwards from there (what an earlier session read is there already). It never finishes by itself:
        it is stopped. Looping and continueTo mean nothing to it. */
    void setShuttle (std::shared_ptr<ShuttleAudio> audio, juce::int64 at);
    bool isShuttle() const noexcept { return shuttle != nullptr; }
    /** Any thread: times normal speed, negative = backwards, 0 = standing still and silent. The audio thread glides to it over one block. */
    void setShuttleSpeed (float timesNormal) noexcept { shuttleSpeed.store (juce::jlimit (-kShuttleMost, kShuttleMost, timesNormal), std::memory_order_relaxed); }
    static constexpr float kShuttleMost = 8.0f;           // (the dial asks for 4 at most)
    static constexpr float kShuttleQuietUnder = 1.0f / 16.0f;      // slower than this the sound fades away to nothing at a standstill (a held sample is not a sound)

    // ---- 4.8.0: gapless A/B (see AbPlan) ----
    /** Before start(): this session - one stereo track, its segments the plan's pieces back to back - is the plan's player: it can be
        sent anywhere along the plan without a gap (AbPlan::jump) and each piece has its own level, live (AbPlan::setGain). It begins at
        the session's start position with a 20 ms fade-in, and ends at the end of the last piece. Looping means nothing to it. */
    void setAb (std::shared_ptr<AbPlan> plan);
    bool isAb() const noexcept { return ab != nullptr; }
    /** The tests (which pull faster than any driver, from the thread that pulls): true when pull (n) would not run dry - the lane being
        heard has n samples or its end, and so has the lane being crossed to. */
    bool abCanPull (int n) const noexcept
    {
        if (ab == nullptr) return true;
        const int w = abWord.load (std::memory_order_acquire);
        auto has = [n] (const AbLane& l) { return ! l.live || l.fifo.getNumReady() >= n || l.done.load (std::memory_order_acquire); };
        return has (abLane[w >> 2]) && ((w & 3) != 3 || has (abLane[1 - (w >> 2)]));
    }
    static constexpr double kAbFadeSeconds = 0.020;

    // ---- audio thread ----
    /** Moves the next n samples into the track buffers. */
    void pull (int n) noexcept;
    const juce::AudioBuffer<float>& trackBuffer (int trackIndex) const noexcept { return trackBuf[(size_t) trackIndex]; }
    int numTracks() const noexcept { return (int) trackBuf.size(); }

    /** While true the session starts again at its start position each time it reaches its end (seamlessly: the disk thread just wraps). Any thread.
        Switched off, the pass that is playing finishes and the session ends (the process windows' auditions). */
    void setLooping (bool on) noexcept { looping = on; }
    /** Where the play carries on to if the loop is let go of (releaseLoop): set before start. Default: nowhere (it ends at the loop's end). */
    void setContinueTo (juce::int64 end) noexcept { continueTo = juce::jmax (endPos, end); }
    /** The take and edit windows' Loop switched off while it plays: the sound goes straight on past the end of the loop (mark 2) to continueTo, without
        a gap - also when the disk reader had already gone round to the start again (that audio is skipped). Any thread. */
    void releaseLoop() noexcept { releaseRequest.store (true); notify(); }       // (wakes the reader at once: the sooner it acts, the less is skipped)

    // ---- any thread ----
    bool isFinished() const noexcept        { return finished.load(); }
    double getSampleRate() const noexcept   { return sampleRate; }
    juce::int64 getPosition() const noexcept { return position.load(); }
    /** Where on the TIMELINE the sound being played is (for automation): the start of what was asked for, plus what has been played, going round with a loop.
        (getPosition() only counts what was played since the start.) */
    juce::int64 getTimelinePosition() const noexcept { return timelineAt (position.load()); }
    /** The timeline place of the sound that went in 'ago' samples before what getTimelinePosition() gives (for automation behind plug-ins that
        delay the sound: see AutomationPlan). Before the start of the play it simply counts back from the start (nothing came from there); round
        a loop it goes back to the end of the loop. */
    juce::int64 getTimelinePositionAgo (juce::int64 ago) const noexcept { return timelineAt (position.load() - juce::jmax ((juce::int64) 0, ago)); }
    /** How far along the timeline (seconds after the start position) the sound is that was played 'playedSeconds' into the session: round and
        round in a loop, straight on once the loop was let go of. For the playhead. */
    double timelineSecondsFromStart (double playedSeconds) const noexcept
    {
        if (sampleRate <= 0.0) return 0.0;
        return (double) (timelineAt ((juce::int64) std::llround (playedSeconds * sampleRate)) - startPos) / sampleRate;
    }
    double getPositionSeconds() const noexcept { return sampleRate > 0 ? (double) position.load() / sampleRate : 0.0; }
    /** Like getPositionSeconds, but between two audio blocks it moves on with the clock (never past the next block), so a playhead drawn from it
        glides instead of stepping a block at a time. For drawing only. */
    double getSmoothPositionSeconds() const noexcept;
    int getUnderruns() const noexcept       { return underruns.load(); }

    /** Opens the reader of one segment's file (null if it cannot be read). */
    using Opener = std::function<std::unique_ptr<juce::AudioFormatReader> (const PlaySegment&)>;
    /** Renders [from, from+n) of the segments into 'out' (one buffer per track). 'readers' has one entry per segment; an entry that is null is
        opened with 'opener' the first time its segment is rendered (none: the segment is skipped). The files are opened as they are needed and
        closed once the render has passed them (see releaseReadersBefore): an edit of thousands of pieces used to open every file the moment Play
        was pressed, with a read buffer for each. Public so tests can check the maths. */
    static void renderSegments (std::vector<std::unique_ptr<juce::AudioFormatReader>>& readers, const std::vector<PlaySegment>& segs,
                                juce::int64 from, int n, std::vector<juce::AudioBuffer<float>>& out, juce::AudioBuffer<float>& scratch,
                                const Opener* opener = nullptr);
    /** Closes the readers of the segments that end at or before 'pos' (they are not needed again unless the play loops). */
    static void releaseReadersBefore (std::vector<std::unique_ptr<juce::AudioFormatReader>>& readers, const std::vector<PlaySegment>& segs, juce::int64 pos);
    /** Renders with this session's own readers (the tests). */
    void renderNow (juce::int64 from, int n, std::vector<juce::AudioBuffer<float>>& out, juce::AudioBuffer<float>& work) { renderSegments (readers, segments, from, n, out, work, &opener); }
    std::vector<std::unique_ptr<juce::AudioFormatReader>>& getReaders() { return readers; }
    int openReaderCount() const { int n = 0; for (auto& r : readers) if (r != nullptr) ++n; return n; }
    /** The read buffer of each open file: 1 MB, less when many are open at once (96 MB between them all), never under 32 KB. */
    static int bufferBytesFor (size_t numOpen) noexcept
    {
        const auto share = (juce::int64) (96 << 20) / (juce::int64) juce::jmax ((size_t) 1, numOpen);
        return (int) juce::jlimit ((juce::int64) (32 << 10), (juce::int64) (1 << 20), share);
    }
    /** An opener for files read through a buffer of bufBytes: used by the session and by the offline render (Bounce). A file whose sample rate is
        not 'rate' (when rate > 0) is refused (null), and 'problem' (if given) says why. */
    static Opener makeOpener (juce::AudioFormatManager& formats, int bufBytes, double rate, juce::String* problem);
    const std::vector<PlaySegment>& getSegments() const { return segments; }

private:
    void run() override;
    void runShuttle();                                 // (4.2.24) the thread, for a shuttle: reads the stretch into the memory
    void pullShuttle (int n) noexcept;                 // (4.2.24) the audio thread, for a shuttle
    // ---- 4.8.0: gapless A/B. Two rings ("lanes"): one is heard, the other is where the reader makes a jump ready. abWord holds the
    // state and which lane is heard, in one word (state | heard << 2), so the two threads always agree on both:
    //   0 playing      the heard lane is filled and read; the other is nobody's (the reader may empty it for a jump)
    //   1 making ready the reader fills the other lane from the place asked for (only the reader leaves 0 and 1)
    //   2 ready        the other lane has its first moments: the audio thread takes it up at its next block (2 -> 3), unless the reader
    //                  takes it back for a newer place first (2 -> 1) - each by compare-and-swap, so only one of them wins
    //   3 crossing     the audio thread reads both and crosses over; at the end it makes the other lane the heard one (-> 0)
    // The session starts in 1 with an empty lane as the heard one: its start is a crossing from silence.
    struct AbLane
    {
        juce::HeapBlock<float> ch[2];
        juce::AbstractFifo fifo { kRing };
        std::atomic<juce::int64> start { 0 };          // reader: the timeline sample of the first sample put in since it was emptied
        std::atomic<bool> done { false };              // reader: it has read to the end of the last piece
        juce::int64 renderPos = 0;                     // reader: where it reads next
        juce::int64 read = 0;                          // audio thread: samples taken out since it was taken up
        int piece = 0;                                 // audio thread: the piece its next sample is in
        float gain = 1.0f;                             // audio thread: the level the last sample handed over had
        bool live = false;                             // audio thread: it has been taken up (the lane the session starts on never is)
    };
    void runAb();
    void pullAb (int n) noexcept;
    int abRead (AbLane&, juce::AudioBuffer<float>& dst, int offset, int m) noexcept;
    std::shared_ptr<AbPlan> ab;
    AbLane abLane[2];
    std::atomic<int> abWord { 0 };
    int abPrime = 4096, abFadeLen = 960, abFadePos = 0;
    float abSmooth = 1.0f;
    juce::AudioBuffer<float> abOld;                    // audio thread: the lane being left, during a crossing
    std::shared_ptr<ShuttleAudio> shuttle;
    std::atomic<float> shuttleSpeed { 0.0f };
    float shuttleNow = 0.0f;                           // audio thread: the speed the last block ended on
    double shuttleP = 0.0;                             // audio thread: where it is in the stretch, in samples, with a fraction
    juce::int64 shuttleFrom = 0;                       // where in the stretch it began (its thread reads outwards from here)
    std::vector<double> shuttlePos;                    // audio thread: each sample of the block - where it is read from,
    std::vector<float> shuttleStep, shuttleGain;       //  how far the next one is (the speed then), and how loud
    /** The timeline place of the sound 'played' samples into the session (see getTimelinePosition). */
    juce::int64 timelineAt (juce::int64 played) const noexcept
    {
        const auto lf = linearFrom.load (std::memory_order_acquire);
        if (lf >= 0 && played >= lf) return linearTimeline.load (std::memory_order_relaxed) + (played - lf);
        if (played < 0 || loopLen <= 0) return startPos + played;
        return startPos + ((looping.load() || played > loopLen) ? played % loopLen : played);
    }
    /** 4.2.29, audio thread: the AreaFix on the n samples just handed over, the first of which was 'played0' into the session. */
    void applyAreaFix (juce::int64 played0, int n) noexcept;
    std::atomic<const AreaFix*> fixNow { nullptr };    // what the audio thread applies (setAreaFix)
    const AreaFix* fixHeard = nullptr;                // audio thread: what the last block applied,
    const AreaFix* fixFrom = nullptr;                 //  the one before it (a new one glides from it for glideLen samples)
    int glideLen = 1, glideLeft = 0;
    std::atomic<juce::uint64> fixHeardGen { 0 };      // the number of the oldest of those still in use: anything older is no longer read
    std::vector<std::shared_ptr<const AreaFix>> fixKeep;   // message thread: the fixes the audio thread may still read
    juce::uint64 fixGen = 0;
    /** Audio thread: copies up to n ready samples into the track buffers at 'offset'; returns how many. */
    int readRing (int offset, int n) noexcept;

    std::vector<int> channelCounts;
    std::vector<PlaySegment> segments;
    std::vector<std::unique_ptr<juce::AudioFormatReader>> readers;      // one per segment, opened as they are needed (disk thread)
    Opener opener;
    juce::AudioFormatManager formats;
    juce::int64 startPos, endPos, renderPos;
    const juce::int64 loopEnd, loopLen;               // the end the session was made with (the loop's end), and start to it
    juce::int64 continueTo;                           // see setContinueTo
    std::atomic<bool> releaseRequest { false };       // see releaseLoop
    // disk thread: how much it has put in the ring, where the pass it is reading began in that count, and where the faded last moments of the
    // passes still in the ring begin in it (a short loop can be several passes ahead of what is heard)
    juce::int64 written = 0, wrapStream = 0;
    std::vector<juce::int64> tails;
    // once the loop is let go of: from consumed sample linearFrom on, the timeline runs straight on from linearTimeline (-1: not let go of)
    std::atomic<juce::int64> linearFrom { -1 }, linearTimeline { 0 };
    // a loop let go of after the reader had already faded its end / gone round: the audio thread skips dropLen samples once it has consumed dropAt
    std::atomic<juce::int64> dropAt { -1 }, dropLen { 0 }, dropTimeline { 0 };
    double sampleRate;
    int maxBlock;

    static constexpr int kRing = 1 << 17;
    juce::AbstractFifo fifo { kRing };
    // [track][channel][kRing]: plain arrays, so no juce::AudioBuffer flag is shared between the two threads. Not cleared when made: only what the
    // reader has written is ever read (40 tracks' worth is 20 MB, and filling it with zeros used to be part of every press of Play)
    std::vector<std::vector<juce::HeapBlock<float>>> ring;
    std::atomic<bool> primed { true };                // see start()
    int primeTarget = 16384;                          // samples the reader must have ready before a start that did not wait plays
    juce::int64 primingWaited = 0;                    // audio thread: samples of silence given while waiting for that (it gives up after 3 s)
    double startedMs = 0.0;
    std::atomic<double> firstSoundMs { 0.0 };
    std::set<juce::String> unreadable;                // disk thread: files that could not be opened (each is logged once)
    std::vector<juce::AudioBuffer<float>> chunk, trackBuf;
    juce::AudioBuffer<float> scratch;
    std::atomic<bool> renderDone { false }, finished { false }, looping { false };
    std::atomic<juce::int64> position { 0 };
    std::atomic<int> underruns { 0 };
    // the clock for getSmoothPositionSeconds: where playback was at the last audio block, when (ms), and how long that block was. clockSeq is odd
    // while the audio thread writes them, so a reader can tell it caught them half written.
    std::atomic<juce::uint32> clockSeq { 0 };
    std::atomic<juce::int64> clockPos { 0 };
    std::atomic<double> clockMs { 0.0 };
    std::atomic<int> clockBlock { 0 };
};

// ---- building segments from the project ----

/** Plays one take (all of its tracks). Timeline sample = take sample + timelineShift. */
std::vector<PlaySegment> segmentsForTake (const Project&, const TakeGroup&, juce::int64 timelineShift = 0);
/** Plays the whole edit with its crossfades. */
std::vector<PlaySegment> segmentsForEdit (const Project&, const EditDef&);
/** fermata 4.2.30 (Find other versions across edit points, asked for on 20 December 2026: "An edit being present, or a reharmoniser or retouch bit
    shouldn't mean that an alternative cant be found as the timing should still basically be the same, as well as the harmonic content"): what the
    search listens to when the marked part is more than one piece. The edit's pieces (not its overdubs: the takes have none) on 'tracks' only, with
    their crossfades and whatever audio a fix swapped in, but none of the volume changes - the takes it is compared with have none either. Each
    segment's trackIndex is the place of its track in 'tracks'; 'channels' gets each one's channel count. Message thread (it reads the project). */
std::vector<PlaySegment> segmentsForMatching (const Project&, const EditDef&, const std::vector<juce::Uuid>& tracks, std::vector<int>& channels);
/** Timeline [from, to) of those segments mixed to one channel the way takematch::analyseRange mixes a take's files: every channel of every track
    added, at 1 / the number of channels (so the fingerprint made from it is comparable with a take's). Reads the files itself: any thread. Stops
    early (what is done so far) when 'cancel' is set. */
std::vector<float> mixForMatching (const std::vector<PlaySegment>&, const std::vector<int>& channels, juce::int64 from, juce::int64 to, double rate,
                                   const std::atomic<bool>* cancel = nullptr);
/** Where a piece's LTC stops (exclusive): see addRegionSegments. 'next' is the following piece of the edit (or nullptr). */
juce::int64 ltcEndOf (const EditRegion&, const EditRegion* next) noexcept;
/** Plays the edit's visual guide on its own, where it stands on the edit's timeline (2.102: its S button). Nothing when there is no guide. */
std::vector<PlaySegment> segmentsForGuide (const Project&, const EditDef&);
/** The track the guide plays on (its own; if that has gone, one with the same name and channels, else the first with as many channels); -1 = none. */
int guideTrackIndex (const Project&, const EditGuide&);
/** 3.68.0: the camera's sound of the edit's video clips, for a session's extra track 'trackIndex' (PlaybackSession::monitorTrack): at each moment
    the sound of the clip whose picture shows there (EditDef::videoAt - the clip that starts last), 5 ms faded where one takes over from another,
    each at its own level (EditVideo::soundDb). 'rate': the session's. 'late' (samples): everything is placed this much later - the delay of the
    mixer the edit plays through, so the camera's sound and the mix reach the outputs together. Empty when no clip has sound. */
std::vector<PlaySegment> cameraSoundSegments (const EditDef&, double rate, int trackIndex, juce::int64 late = 0);
/** Plays one region's raw files on the timeline of the file's own samples (the trim window's 'play original'). */
std::vector<PlaySegment> segmentsForRegionOriginal (const Project&, const EditRegion&);
} // namespace td
