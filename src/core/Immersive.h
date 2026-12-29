#pragma once
#include "Surround.h"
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

/** Where each channel of a monitor layout is heard in the room: m[i * channels (room) + j] = the gain of the layout's channel i in the room's
    channel j. A layout the room cannot play (roomPlays): the fold-down of Surround.h instead, so there is always sound. Allocates nothing. */
inline void placeMatrix (BusFormat monitor, BusFormat room, float* m) noexcept
{
    const auto& a = surround::layout (monitor); const auto& r = surround::layout (room);
    for (int i = 0; i < a.count * r.count; ++i) m[i] = 0.0f;
    if (! roomPlays (room, monitor)) { surround::foldMatrix (monitor, room, m); return; }
    for (int i = 0; i < a.count; ++i) detail::home (a.spk[i], r, m + i * r.count);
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

/** How a source reaches the encoder bus (a bus of format 'room' heard as 'monitor'):
      panFormat   the layout a mono / stereo source is panned in - the monitor layout for an object, the 7.1.2 bed for a bed source;
      post        what takes that layout's channels to the room's: channels (panFormat) x channels (room) gains (bed: the bed folded to the
                  monitor layout; then, for both, the layout placed in the room). Empty when it is the plain case (an object, heard in the room's
                  own format): the panner's gains are the room's channels already. */
struct PanPath
{
    BusFormat panFormat = BusFormat::Stereo;
    std::vector<float> post;
};
inline PanPath panPath (BusFormat room, BusFormat monitor, bool bed)
{
    PanPath p;
    room = surround::speakersOf (room);
    p.panFormat = bed ? kBedFormat : monitor;
    if (! bed && monitor == room) return p;
    const int pc = surround::channels (p.panFormat), mc = surround::channels (monitor), rc = surround::channels (room);
    std::vector<float> place ((size_t) mc * (size_t) rc, 0.0f);
    placeMatrix (monitor, room, place.data());
    p.post.assign ((size_t) pc * (size_t) rc, 0.0f);
    if (! bed) { p.post = place; return p; }
    std::vector<float> fold ((size_t) pc * (size_t) mc, 0.0f);
    surround::foldMatrix (kBedFormat, monitor, fold.data());
    multiply (fold.data(), pc, mc, place.data(), rc, p.post.data());
    return p;
}

/** A surround bus of format 'src' into the encoder bus: channels (src) x channels (room) gains - folded to the monitor layout, then placed in the
    room. (The same format and the room's own layout: one for one.) */
inline std::vector<float> busPath (BusFormat src, BusFormat room, BusFormat monitor)
{
    room = surround::speakersOf (room);
    const int sc = surround::channels (src), mc = surround::channels (monitor), rc = surround::channels (room);
    std::vector<float> fold ((size_t) sc * (size_t) mc, 0.0f), place ((size_t) mc * (size_t) rc, 0.0f), out ((size_t) sc * (size_t) rc, 0.0f);
    surround::foldMatrix (src, monitor, fold.data());
    placeMatrix (monitor, room, place.data());
    multiply (fold.data(), sc, mc, place.data(), rc, out.data());
    return out;
}
} // namespace immersive
} // namespace td
