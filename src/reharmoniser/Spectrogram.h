#pragma once
/** Re-HarmoniSer core: the spectrogram picture (plain C++17, no JUCE).
    Two analysis windows are blended: a long one (fine pitch) for low and middle pitches, a short one (sharp in time) for the top, with a smooth
    cross-over. Every channel has its own picture stored as 0..255 = -127.5..0 dBFS; the picture you see is the channels added by POWER, each with
    its own "see" gain (the visual mixer). It reproduces the Python prototype's Spectrogram. */
#include "Dsp.h"
#include <atomic>
#include <cstdint>

namespace rehar
{
struct Spectrogram
{
    static constexpr double kFmax = 8000.0, kShortS = 0.043, kCrossLo = 500.0, kCrossHi = 3000.0;
    static constexpr int kMaxFrames = 7000;
    enum class Detail { Pitch, Balanced, Time };

    int sr = 0, sr2 = 0;               // file rate and analysis rate (<= 24 kHz)
    size_t N = 0, hop = 0, nb = 0, nf = 0;
    double df = 0.0;                   // Hz per bin
    double ref = 0.0;                  // dB level that is shown as the top of the colour scale
    std::vector<std::vector<uint8_t>> db;   // [channel][frame * nb + bin]
    Vec gain;                          // linear "see" gain per channel
    std::vector<std::vector<float>> low;    // 3.37.0: the channels at the analysis rate (sr2), kept for the sharp picture fermata draws over this one
    Detail detail = Detail::Balanced;       // 4.2.21: what it was built with (a channel analysed later is analysed the same way)
    size_t lowLength = 0;                   //         ... and how long every channel is at the analysis rate

    /** Analyses the channels (all the same length). Throws Cancelled / std::runtime_error.
        4.2.21 (asked for on 15 December 2026: a quick picture from the channels the user chooses - "they can simply turn some off"): 'only' -
        one entry per channel, 0 = not analysed now. Such a channel takes no time and no memory (db[c] and low[c] stay empty) and is not in the
        picture until analyse() and put() bring it in - which the editor does when its See mixer first shows it. Null, not one entry per
        channel, or none marked: all of them, as before. What is made for a channel is the same whenever it is made. */
    void build (const std::vector<Span>& chans, int sampleRate, Detail d = Detail::Balanced, const Hooks& hooks = {}, const std::vector<char>* only = nullptr);
    /** Whether channel c has been analysed (is in the picture, at its see gain). */
    bool has (size_t c) const { return c < db.size() && ! db[c].empty(); }
    /** One channel's part of the picture, made exactly as build() makes it. analyse() changes nothing here (it may run on a job thread while the
        picture is shown and its sharp picture is being drawn); put() then brings the channel in - on the thread that owns the picture, with no
        job running on it - and setGains() (or findRef through it) is to follow. Throws Cancelled / std::runtime_error. */
    struct Channel { std::vector<uint8_t> db; std::vector<float> low; };
    Channel analyse (const Span& chan, const Hooks& hooks = {}) const;
    void put (size_t c, Channel&& ch);
    /** Changes the see gains (linear, one per channel) and re-finds the colour reference. */
    void setGains (const Vec& g);
    /** The channels added by power at one frame, in dB, bins 0..nb-1. */
    void combineFrame (size_t frame, std::vector<float>& outDb) const;
    double binHz (size_t bin) const { return (double) bin * df; }
private:
    void findRef();
    void analyseChannel (const std::vector<float>& x, std::vector<uint8_t>& out, const Hooks& hooks, std::atomic<bool>& stop) const;
};
} // namespace rehar
