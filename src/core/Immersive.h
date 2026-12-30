#pragma once
#include "Surround.h"
#include "Binaural.h"
#include <cmath>
#include <vector>

namespace td
{
/** 4.3.0: the immersive mix (docs/IMMERSIVE.md) - what the engine and the windows need to know about the ENCODER BUS of an immersive mix: the
    mixer's main Ext Bus in a surround format (the room's), which can be heard in any speaker layout the room can play.

    Everything here is pure (no project, no engine) and allocates nothing where the audio thread could call it, so the tests can check every
    number. Asked for on 29 December 2026: "We should also be able to switch between speaker sets, including headphones, binaural, stereo". */
namespace immersive
{
/** The bed a source that is "in the bed" is panned into: the largest bed the Dolby Atmos Master ADM profile allows (AdmWriter.h). */
constexpr BusFormat kBedFormat = BusFormat::S712;

/** The formats a room can be: every surround format but the two monitor formats of the Dolby Atmos Composer (their headphone pair is the
    Composer's own). In menu order. */
inline std::vector<BusFormat> roomFormats()
{
    return { BusFormat::S51, BusFormat::S71, BusFormat::S712, BusFormat::S514, BusFormat::S714, BusFormat::S914, BusFormat::S916 };
}

namespace detail
{
    using Spk = surround::Spk;
    /** Where speaker s of a layout is heard in a room: gains into the room's channels ('row', one per channel of 'room'). False: the room cannot
        play it. A speaker the room has: itself. A 5.1 layout's Ls / Rs in a room with side and rear surrounds: the SIDE surrounds (as a 5.1 mix is
        played in a 7.1 room). A top middle in a room with top fronts and top rears: both, 3 dB down each (a phantom between them). Nothing else:
        a layout with a speaker the room has no place for is not offered. */
    inline bool home (Spk s, const surround::Layout& room, float* row) noexcept
    {
        constexpr float k3dB = 0.70710678f;
        if (const int j = room.indexOf (s); j >= 0) { row[j] += 1.0f; return true; }
        auto one = [&] (Spk t) { const int j = room.indexOf (t); if (j < 0) return false; row[j] += 1.0f; return true; };
        auto two = [&] (Spk a, Spk b) { const int i = room.indexOf (a), j = room.indexOf (b); if (i < 0 || j < 0) return false; row[i] += k3dB; row[j] += k3dB; return true; };
        switch (s)
        {
            case Spk::Ls:  return one (Spk::Lss);
            case Spk::Rs:  return one (Spk::Rss);
            case Spk::Ltm: return two (Spk::Ltf, Spk::Ltr);
            case Spk::Rtm: return two (Spk::Rtf, Spk::Rtr);
            default:       return false;
        }
    }
}

/** Can a room of format 'room' play the speaker layout f? (Itself; stereo; any layout each of whose speakers has a place in it: detail::home.) */
inline bool roomPlays (BusFormat room, BusFormat f) noexcept
{
    room = surround::speakersOf (room);
    if (surround::isMonitorFormat (f) || ! surround::isSurround (room)) return false;
    if (f == room || f == BusFormat::Stereo) return true;
    const auto& a = surround::layout (f); const auto& r = surround::layout (room);
    if (a.count > r.count) return false;
    float row[kMaxBusChannels];
    for (int i = 0; i < a.count; ++i)
    {
        for (int j = 0; j < r.count; ++j) row[j] = 0.0f;
        if (! detail::home (a.spk[i], r, row)) return false;
    }
    return true;
}

/** a (rows x mid) times b (mid x cols) into out (rows x cols). Small matrices of gains: plain loops, allocates nothing. */
inline void multiply (const float* a, int rows, int mid, const float* b, int cols, float* out) noexcept
{
    for (int i = 0; i < rows; ++i)
        for (int j = 0; j < cols; ++j)
        {
            float s = 0.0f;
            for (int k = 0; k < mid; ++k) s += a[i * mid + k] * b[k * cols + j];
            out[i * cols + j] = s;
        }
}

/** 4.4.0: a saved monitor value that is no speaker layout - the room heard on HEADPHONES through fermata's own binaural render (Binaural.h).
    The bus itself goes on mixing for the room's own speakers (its meters, its plug-ins, a bounce of it); only what reaches the outputs is
    the headphone pair, on the room's left and right. Saved as "binaural". */
constexpr int kMonitorBinaural = -1;
inline bool monitorIsBinaural (int saved) noexcept { return saved == kMonitorBinaural; }

// ------------------------------------------------------------------ Dolby's own settings (4.4.0)
/** One layout's TRIMS, as the Dolby Atmos Renderer's "Trim and downmix controls" has them: how much quieter what is in the surrounds and
    what is overhead is played when the mix is heard in that (smaller) layout, and the two front / back balances. Automatic (manual off):
    the renderer's own values - which Dolby does not publish, so fermata's monitor applies none then, and neither balance ever (their law is
    not published either): all of these are kept for the FILE, where Dolby's renderer and the encoders read them. */
struct Trim
{
    bool manual = false;
    float surroundDb = 0.0f;        // 0 .. -9
    float heightDb = 0.0f;          // 0 .. -12
    float overhead = 0.0f;          // front / back balance of what is overhead: -1 (back) .. +1 (front), 0 = as mixed
    float listener = 0.0f;          // ... of what is at ear level
    bool operator== (const Trim& o) const noexcept { return manual == o.manual && surroundDb == o.surroundDb && heightDb == o.heightDb && overhead == o.overhead && listener == o.listener; }
    bool operator!= (const Trim& o) const noexcept { return ! (*this == o); }
};
constexpr float kTrimSurroundMin = -9.0f, kTrimHeightMin = -12.0f;

/** The layouts that have trims of their own, in Dolby's order. */
enum TrimLayout : int { Trim20Direct = 0, Trim51 = 1, Trim512 = 2, Trim514 = 3, Trim71 = 4 };
constexpr int kTrimLayouts = 5;
inline const char* trimLayoutKey (int i) noexcept   { static const char* k[] = { "2.0direct", "5.1", "5.1.2", "5.1.4", "7.1" }; return k[juce::jlimit (0, kTrimLayouts - 1, i)]; }
inline const char* trimLayoutName (int i) noexcept  { static const char* k[] = { "2.0 Direct", "5.1 and 2.0", "5.1.2", "5.1.4", "7.1" }; return k[juce::jlimit (0, kTrimLayouts - 1, i)]; }

/** How a 7.1 render becomes 5.1 (and 5.1.x), and how that 5.1 becomes stereo: Dolby's downmix controls. Saved by key. */
enum Downmix51 : int { Down51LoRo = 0, Down51ProLogicIIx = 1, Down51Direct = 2, Down51DirectRoom = 3 };
enum Downmix20 : int { Down20LoRo = 0, Down20LtRt = 1, Down20LtRtPhase90 = 2 };
constexpr int kDownmix51Count = 4, kDownmix20Count = 3;
inline const char* downmix51Key (int i) noexcept    { static const char* k[] = { "loro", "pl2x", "direct", "directRoom" }; return k[juce::jlimit (0, kDownmix51Count - 1, i)]; }
inline const char* downmix51Name (int i) noexcept   { static const char* k[] = { "Lo/Ro (default)", "Dolby Pro Logic IIx", "Direct render", "Direct render with room balance" }; return k[juce::jlimit (0, kDownmix51Count - 1, i)]; }
inline const char* downmix20Key (int i) noexcept    { static const char* k[] = { "loro", "ltrt", "ltrt90" }; return k[juce::jlimit (0, kDownmix20Count - 1, i)]; }
inline const char* downmix20Name (int i) noexcept   { static const char* k[] = { "Lo/Ro (default)", "Lt/Rt (Dolby Pro Logic II)", "Lt/Rt (Dolby Pro Logic II) with phase 90" }; return k[juce::jlimit (0, kDownmix20Count - 1, i)]; }
inline int parseDownmix51 (const juce::String& k) noexcept { for (int i = 0; i < kDownmix51Count; ++i) if (k == downmix51Key (i)) return i; return Down51LoRo; }
inline int parseDownmix20 (const juce::String& k) noexcept { for (int i = 0; i < kDownmix20Count; ++i) if (k == downmix20Key (i)) return i; return Down20LoRo; }

/** 4.9.0: a fourth-order Butterworth low-pass (24 dB an octave; two biquads) for one channel - the LFE speaker of an immersive mix's
    encoder bus, so that the low-pass the Dolby Atmos file's LFE gets on export (AtmosExportSettings::lfeLowPass, adm::LfeLowPass: the same
    order and frequency) is HEARD as well. design() on the message thread, process() on the audio thread; nothing is allocated. */
struct LowPass4
{
    void design (double hz, double sampleRate) noexcept
    {
        const double qs[2] = { 0.54119610014619698, 1.3065629648763766 };
        const double w0 = 2.0 * 3.14159265358979323846 * juce::jlimit (1.0, 0.45 * sampleRate, hz) / sampleRate;
        const double cs = std::cos (w0), sn = std::sin (w0);
        for (int k = 0; k < 2; ++k)
        {
            const double alpha = sn / (2.0 * qs[k]), a0 = 1.0 + alpha;
            b0[k] = (1.0 - cs) * 0.5 / a0; b1[k] = (1.0 - cs) / a0; b2[k] = b0[k];
            a1[k] = -2.0 * cs / a0; a2[k] = (1.0 - alpha) / a0;
        }
        reset();
    }
    void reset() noexcept { for (int k = 0; k < 2; ++k) z1[k] = z2[k] = 0.0; }
    void process (float* x, int n) noexcept
    {
        for (int k = 0; k < 2; ++k)
        {
            double s1 = z1[k], s2 = z2[k];
            for (int i = 0; i < n; ++i)
            {
                const double in = (double) x[i], out = b0[k] * in + s1;
                s1 = b1[k] * in - a1[k] * out + s2;
                s2 = b2[k] * in - a2[k] * out;
                x[i] = (float) out;
            }
            z1[k] = std::abs (s1) < 1.0e-30 ? 0.0 : s1; z2[k] = std::abs (s2) < 1.0e-30 ? 0.0 : s2;      // (no denormals left ringing)
        }
    }
    double b0[2] = { 1.0, 1.0 }, b1[2] = {}, b2[2] = {}, a1[2] = {}, a2[2] = {}, z1[2] = {}, z2[2] = {};
};

/** Everything of Dolby's that belongs to an immersive mix as a whole (MixerState::dolby): the downmixes, the trims, and the binaural render
    mode of each channel of the BED (the 7.1.2 bed of kBedFormat: L R C LFE Lss Rss Lrs Rrs Ltm Rtm). An object's mode is its own
    (SendState::binMode). Dolby's defaults: Lo/Ro twice, every trim automatic, every mode Mid; the LFE has none (always Off).
    Message thread only: the engine reads it when it builds its plan. */
struct DolbySettings
{
    static constexpr int kBedChannels = 10;
    static constexpr int kBedLfe = 3;
    int downmix51 = Down51LoRo, downmix20 = Down20LoRo;
    Trim trims[kTrimLayouts];
    int bedModes[kBedChannels];
    DolbySettings() noexcept { for (auto& m : bedModes) m = binaural::kDefaultMode; bedModes[kBedLfe] = binaural::Off; }
    bool operator== (const DolbySettings& o) const noexcept
    {
        if (downmix51 != o.downmix51 || downmix20 != o.downmix20) return false;
        for (int i = 0; i < kTrimLayouts; ++i) if (trims[i] != o.trims[i]) return false;
        for (int i = 0; i < kBedChannels; ++i) if (bedModes[i] != o.bedModes[i]) return false;
        return true;
    }
    bool operator!= (const DolbySettings& o) const noexcept { return ! (*this == o); }
    bool isDefault() const noexcept { return *this == DolbySettings(); }
};

/** The trims a monitor layout is heard with: the layout's own, when they are set by hand; null: none (automatic, or a layout that has
    none - 7.1.2 and everything with four or more speakers overhead and side and rear surrounds). */
inline const Trim* activeTrim (BusFormat monitor, const DolbySettings& d) noexcept
{
    const int i = monitor == BusFormat::Stereo || monitor == BusFormat::S51 ? (int) Trim51 : monitor == BusFormat::S514 ? (int) Trim514 : monitor == BusFormat::S71 ? (int) Trim71 : -1;
    return i >= 0 && d.trims[i].manual ? &d.trims[i] : nullptr;
}

/** How much quieter (dB, 0 or below) a sound at y (+1 front .. -1 back) and z (0 ear level .. 1 overhead) is played under a surround trim
    and a height trim: the surround trim grows from nothing at the front wall to all of it from the middle of the room back, the height
    trim from nothing at ear level to all of it overhead, and between the two layers it is the mix of both (linear in dB). Allocates
    nothing: the audio thread calls it for every object, every block. */
inline float trimDb (float y, float z, float surroundDb, float heightDb) noexcept
{
    if (! std::isfinite (y)) y = 1.0f;
    if (! std::isfinite (z)) z = 0.0f;
    y = juce::jlimit (-1.0f, 1.0f, y); z = juce::jlimit (0.0f, 1.0f, z);
    const float back = juce::jlimit (0.0f, 1.0f, 1.0f - y);
    return (1.0f - z) * surroundDb * back + z * heightDb;
}
inline float trimGain (float y, float z, float surroundDb, float heightDb) noexcept
{
    const float dB = trimDb (y, z, surroundDb, heightDb);
    return dB == 0.0f ? 1.0f : std::pow (10.0f, dB / 20.0f);
}
/** ... and a speaker's own (a bed channel, a channel of a surround bus): where that speaker is. An LFE has none. */
inline float speakerTrimGain (surround::Spk s, const Trim& t) noexcept
{
    const auto& i = surround::info (s);
    return i.lfe || i.phones ? 1.0f : trimGain (i.y, i.z, t.surroundDb, t.heightDb);
}

namespace detail
{
    constexpr float kMinus1_2dB = 0.87096359f, kMinus6_2dB = 0.48977882f, kMinus3dB = 0.70710678f;

    /** Dolby's 5.1 downmix of a 7.1 (7.1.4) render: 'from' is 7.1 or 7.1.4, 'to' 5.1 or 5.1.4; m = channels (from) x channels (to).
        Lo/Ro (and the direct renders, for anything that is channels already): Ls = Lss + Lrs. Pro Logic IIx: Ls = Lss + Lrs at -1.2 dB
        + Rrs at -6.2 dB (the rears cross). Every other speaker straight across. */
    inline void sevenToFive (BusFormat from, BusFormat to, int mode, float* m) noexcept
    {
        const auto& a = surround::layout (from); const auto& b = surround::layout (to);
        for (int i = 0; i < a.count * b.count; ++i) m[i] = 0.0f;
        const float rear = mode == Down51ProLogicIIx ? kMinus1_2dB : 1.0f, cross = mode == Down51ProLogicIIx ? kMinus6_2dB : 0.0f;
        const int ls = b.indexOf (Spk::Ls), rs = b.indexOf (Spk::Rs);
        for (int i = 0; i < a.count; ++i)
        {
            float* row = m + i * b.count;
            if (const int j = b.indexOf (a.spk[i]); j >= 0) { row[j] = 1.0f; continue; }
            if (ls < 0 || rs < 0) continue;
            switch (a.spk[i])
            {
                case Spk::Lss: row[ls] = 1.0f; break;
                case Spk::Rss: row[rs] = 1.0f; break;
                case Spk::Lrs: row[ls] = rear; row[rs] = cross; break;
                case Spk::Rrs: row[rs] = rear; row[ls] = cross; break;
                default: break;
            }
        }
    }
    /** Dolby's stereo downmix of that 5.1 (the first six channels of 5.1 or 5.1.4; anything overhead is not there any more by then, so
        'from' is 5.1): m = 6 x 2. Lo/Ro: centre and surrounds 3 dB down, no LFE. Lt/Rt: a Pro Logic II encoder's matrix - the surrounds
        at -1.2 dB to their own side and -6.2 dB to the other, turned over on the left. (With phase 90 the real thing also turns the
        surrounds a quarter of a wave; here it is heard as the plain Lt/Rt: the setting is for the file.) */
    inline void fiveToTwo (int mode, float* m) noexcept
    {
        const auto& a = surround::layout (BusFormat::S51);
        for (int i = 0; i < a.count * 2; ++i) m[i] = 0.0f;
        const bool lt = mode != Down20LoRo;
        for (int i = 0; i < a.count; ++i)
        {
            float* row = m + i * 2;
            switch (a.spk[i])
            {
                case Spk::L:  row[0] = 1.0f; break;
                case Spk::R:  row[1] = 1.0f; break;
                case Spk::C:  row[0] = kMinus3dB; row[1] = kMinus3dB; break;
                case Spk::Ls: if (lt) { row[0] = -kMinus1_2dB; row[1] = kMinus6_2dB; } else row[0] = kMinus3dB; break;
                case Spk::Rs: if (lt) { row[0] = -kMinus6_2dB; row[1] = kMinus1_2dB; } else row[1] = kMinus3dB; break;
                default: break;
            }
        }
    }
    inline bool fiveFamily (BusFormat monitor) noexcept { return monitor == BusFormat::Stereo || monitor == BusFormat::S51 || monitor == BusFormat::S514; }
}

/** How something that is CHANNELS already (the 7.1.2 bed, a surround bus) is heard in a monitor layout under Dolby's settings:
    channels (src) x channels (monitor) gains. Its channels are trimmed first (the monitor layout's trims, when set by hand), as Dolby's
    renderer does before any downmix; then, for stereo, 5.1 and 5.1.4, a layout with side and rear surrounds goes through 7.1 (7.1.4) and
    the chosen 5.1 downmix, and for stereo through the chosen stereo downmix after that. Everything else: Surround.h's fold-down, as 4.3.0. */
inline std::vector<float> downmixMatrix (BusFormat src, BusFormat monitor, const DolbySettings& d)
{
    const auto& a = surround::layout (src);
    const int sc = a.count, mc = surround::channels (monitor);
    std::vector<float> out ((size_t) sc * (size_t) mc, 0.0f);
    if (! detail::fiveFamily (monitor)) surround::foldMatrix (src, monitor, out.data());
    else
    {
        const BusFormat five = monitor == BusFormat::S514 ? BusFormat::S514 : BusFormat::S51;
        const int fc = surround::channels (five);
        std::vector<float> to5 ((size_t) sc * (size_t) fc, 0.0f);
        if (a.has (surround::Spk::Lss) && a.has (surround::Spk::Lrs))
        {
            const BusFormat seven = five == BusFormat::S514 ? BusFormat::S714 : BusFormat::S71;
            const int vc = surround::channels (seven);
            std::vector<float> to7 ((size_t) sc * (size_t) vc, 0.0f), down ((size_t) vc * (size_t) fc, 0.0f);
            surround::foldMatrix (src, seven, to7.data());
            detail::sevenToFive (seven, five, d.downmix51, down.data());
            multiply (to7.data(), sc, vc, down.data(), fc, to5.data());
        }
        else surround::foldMatrix (src, five, to5.data());
        if (monitor == BusFormat::Stereo)
        {
            float two[6 * 2];
            detail::fiveToTwo (d.downmix20, two);
            multiply (to5.data(), sc, 6, two, 2, out.data());
        }
        else out = to5;
    }
    if (const auto* t = activeTrim (monitor, d))
        for (int i = 0; i < sc; ++i)
        {
            const float g = speakerTrimGain (a.spk[i], *t);
            if (g != 1.0f) for (int j = 0; j < mc; ++j) out[(size_t) i * (size_t) mc + (size_t) j] *= g;
        }
    return out;
}

/** The layouts the monitor switch of a room offers: the room's own first, then every smaller one it can play, biggest first, stereo last. */
inline std::vector<BusFormat> monitorChoices (BusFormat room)
{
    room = surround::speakersOf (room);
    std::vector<BusFormat> out;
    if (! surround::isSurround (room)) return out;
    out.push_back (room);
    const BusFormat order[] = { BusFormat::S916, BusFormat::S914, BusFormat::S714, BusFormat::S514, BusFormat::S712, BusFormat::S71, BusFormat::S51 };
    for (auto f : order) if (f != room && roomPlays (room, f)) out.push_back (f);
    out.push_back (BusFormat::Stereo);
    return out;
}

/** The layout a saved monitor value means in a room: 0, or anything the room cannot play, is the room's own. */
inline BusFormat monitorFormat (BusFormat room, int saved) noexcept
{
    room = surround::speakersOf (room);
    if (saved == 0) return room;
    int n = 0; const auto* t = surround::allLayouts (n);
    for (int i = 0; i < n; ++i) if ((int) t[i].format == saved && roomPlays (room, t[i].format)) return t[i].format;
    return room;
}

/** 4.4.0: the monitor switch's choices as SAVED values (BusState::monitor), in menu order: 0 (the room's own layout), each smaller layout
    the room can play, stereo - and headphones last. */
inline std::vector<int> monitorCodes (BusFormat room)
{
    std::vector<int> out;
    const auto f = monitorChoices (room);
    for (size_t i = 0; i < f.size(); ++i) out.push_back (i == 0 ? 0 : (int) f[i]);
    if (! f.empty()) out.push_back (kMonitorBinaural);
    return out;
}
/** A saved value as one of those choices (anything the room cannot play: the room's own). */
inline int monitorCode (BusFormat room, int saved) noexcept
{
    if (monitorIsBinaural (saved)) return saved;
    const auto f = monitorFormat (room, saved);
    return f == surround::speakersOf (room) ? 0 : (int) f;
}
inline juce::String monitorName (BusFormat room, int code)
{
    return monitorIsBinaural (code) ? juce::String ("Headphones (binaural)") : surround::name (monitorFormat (room, code));
}

/** Where each channel of a monitor layout is heard in the room: m[i * channels (room) + j] = the gain of the layout's channel i in the room's
    channel j. A layout the room cannot play (roomPlays): the fold-down of Surround.h instead, so there is always sound. Allocates nothing. */
inline void placeMatrix (BusFormat monitor, BusFormat room, float* m) noexcept
{
    const auto& a = surround::layout (monitor); const auto& r = surround::layout (room);
    for (int i = 0; i < a.count * r.count; ++i) m[i] = 0.0f;
    if (! roomPlays (room, monitor)) { surround::foldMatrix (monitor, room, m); return; }
    for (int i = 0; i < a.count; ++i) detail::home (a.spk[i], r, m + i * r.count);
}

/** How a source reaches the encoder bus (a bus of format 'room' heard as 'monitor'):
      panFormat   the layout a mono / stereo source is panned in - for an object the monitor layout (4.4.0: or, for stereo, 5.1 and 5.1.4,
                  the 7.1 / 7.1.4 that Dolby's Lo/Ro and Pro Logic IIx downmixes start from); the 7.1.2 bed for a bed source;
      post        what takes that layout's channels to the room's: channels (panFormat) x channels (room) gains (the downmix to the monitor
                  layout, then the layout placed in the room). Empty when it is the plain case (an object, heard in the room's own
                  format, nothing to downmix): the panner's gains are the room's channels already;
      trim...     an OBJECT's trims (dB, 0 = none): applied by where it is, every block (trimGain) - a bed source's are in 'post';
      roomBalance an object, "Direct render with room balance": the front half of the room is panned from the front speakers to the
                  surrounds, the back half is the surrounds alone (roomBalanceY). */
struct PanPath
{
    BusFormat panFormat = BusFormat::Stereo;
    std::vector<float> post;
    float trimSurroundDb = 0.0f, trimHeightDb = 0.0f;
    bool roomBalance = false;
};
/** "Direct render with room balance": where the panner's y is heard. */
inline float roomBalanceY (float y) noexcept { return y >= 0.0f ? 2.0f * y - 1.0f : -1.0f; }

inline PanPath panPath (BusFormat room, BusFormat monitor, bool bed, const DolbySettings& d = DolbySettings())
{
    PanPath p;
    room = surround::speakersOf (room);
    const int mc = surround::channels (monitor), rc = surround::channels (room);
    std::vector<float> place ((size_t) mc * (size_t) rc, 0.0f);
    placeMatrix (monitor, room, place.data());
    if (bed)
    {
        p.panFormat = kBedFormat;
        const int pc = surround::channels (kBedFormat);
        const auto down = downmixMatrix (kBedFormat, monitor, d);
        p.post.assign ((size_t) pc * (size_t) rc, 0.0f);
        multiply (down.data(), pc, mc, place.data(), rc, p.post.data());
        return p;
    }
    if (const auto* t = activeTrim (monitor, d)) { p.trimSurroundDb = t->surroundDb; p.trimHeightDb = t->heightDb; }
    if (! detail::fiveFamily (monitor))
    {
        p.panFormat = monitor;
        if (monitor != room) p.post = place;
        return p;
    }
    const BusFormat five = monitor == BusFormat::S514 ? BusFormat::S514 : BusFormat::S51;
    const bool direct = d.downmix51 == Down51Direct || d.downmix51 == Down51DirectRoom;
    p.roomBalance = d.downmix51 == Down51DirectRoom;
    p.panFormat = direct ? five : five == BusFormat::S514 ? BusFormat::S714 : BusFormat::S71;
    const int pc = surround::channels (p.panFormat), fc = surround::channels (five);
    std::vector<float> chain ((size_t) pc * (size_t) fc, 0.0f);
    if (direct) for (int i = 0; i < pc; ++i) chain[(size_t) i * (size_t) fc + (size_t) i] = 1.0f;
    else detail::sevenToFive (p.panFormat, five, d.downmix51, chain.data());
    if (monitor == BusFormat::Stereo)
    {
        float two[6 * 2];
        detail::fiveToTwo (d.downmix20, two);
        std::vector<float> c2 ((size_t) pc * 2, 0.0f);
        multiply (chain.data(), pc, 6, two, 2, c2.data());
        chain = c2;
    }
    if (direct && monitor == room && monitor != BusFormat::Stereo) return p;          // (panned straight for the room's own speakers: nothing more to do)
    p.post.assign ((size_t) pc * (size_t) rc, 0.0f);
    multiply (chain.data(), pc, mc, place.data(), rc, p.post.data());
    return p;
}

/** A surround bus of format 'src' into the encoder bus: channels (src) x channels (room) gains - heard in the monitor layout under
    Dolby's settings (downmixMatrix), then placed in the room. (The same format, the room's own layout and no trims: one for one.) */
inline std::vector<float> busPath (BusFormat src, BusFormat room, BusFormat monitor, const DolbySettings& d = DolbySettings())
{
    room = surround::speakersOf (room);
    const int sc = surround::channels (src), mc = surround::channels (monitor), rc = surround::channels (room);
    std::vector<float> place ((size_t) mc * (size_t) rc, 0.0f), out ((size_t) sc * (size_t) rc, 0.0f);
    const auto down = downmixMatrix (src, monitor, d);
    placeMatrix (monitor, room, place.data());
    multiply (down.data(), sc, mc, place.data(), rc, out.data());
    return out;
}

// ------------------------------------------------------------------ headphones (4.4.0)
/** The room's speakers as the headphone render's virtual speakers (Binaural.h), in the order of the room's channels. */
inline std::vector<binaural::Speaker> binauralSpeakers (BusFormat room)
{
    const auto& l = surround::layout (surround::speakersOf (room));
    std::vector<binaural::Speaker> out;
    for (int i = 0; i < l.count; ++i) { const auto& s = surround::info (l.spk[i]); out.push_back ({ s.az, s.el, s.lfe }); }
    return out;
}

/** The binaural render mode each of the ROOM's channels is heard in for everything that is not an object (a bed source, a surround
    bus): the mode of the bed channel that plays there - of the bed channel that is loudest in that speaker when the 7.1.2 bed is played
    in the room (a 7.1.4 room's top fronts and top rears: the bed's top middles; a 5.1 room's surrounds: its side surrounds). The LFE:
    Off (the renderer plays an LFE to both ears with no model whatever the mode). modes: one per channel of the room. */
inline void bedRoomModes (BusFormat room, const DolbySettings& d, int* modes) noexcept
{
    room = surround::speakersOf (room);
    const auto& r = surround::layout (room); const auto& b = surround::layout (kBedFormat);
    float m[DolbySettings::kBedChannels * kMaxBusChannels];
    for (auto& v : m) v = 0.0f;
    if (roomPlays (room, kBedFormat)) placeMatrix (kBedFormat, room, m); else surround::foldMatrix (kBedFormat, room, m);
    for (int j = 0; j < r.count; ++j)
    {
        int best = -1; float most = 0.0f;
        for (int i = 0; i < b.count; ++i) if (const float g = std::abs (m[i * r.count + j]); g > most + 1.0e-6f) { most = g; best = i; }
        if (best < 0)                                                             // (a speaker the bed never reaches - the wides: as the nearest bed speaker)
        {
            float nearest = 1.0e9f;
            const auto& a = surround::info (r.spk[j]);
            for (int i = 0; i < b.count; ++i)
            {
                const auto& c = surround::info (b.spk[i]);
                if (c.lfe) continue;
                const float dd = (a.x - c.x) * (a.x - c.x) + (a.y - c.y) * (a.y - c.y) + 4.0f * (a.z - c.z) * (a.z - c.z);      // (a top speaker: as the bed's top)
                if (dd < nearest) { nearest = dd; best = i; }
            }
        }
        modes[j] = surround::info (r.spk[j]).lfe || best < 0 ? (int) binaural::Off : binaural::cleanMode (d.bedModes[best]);
    }
}
} // namespace immersive
} // namespace td
