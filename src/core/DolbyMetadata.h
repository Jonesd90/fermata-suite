#pragma once
#include <juce_core/juce_core.h>
#include <vector>

namespace td
{
/** 4.5.0 (the immersive mix, build 3: docs/IMMERSIVE.md): Dolby's own metadata chunk of a Dolby Atmos master file, 'dbmd' - where the
    binaural render mode of every bed channel and object, the downmix choices and the trims travel with the file. Asked for on 29 December
    2026: "Could you research all of the settings that Dolby Atmos needs and try building a package for it. Also, can we export directly
    as an .ADM file for sending directly to Apple music etc?"

    Dolby does not publish the layout of its two Atmos segments. What is written here is put together from what IS public:
      - the chunk itself (a version, then segments: an id, a size, the payload, a checksum; id 0 ends them): EBU Tech 3285 Supplement 6;
      - the Dolby Digital Plus segment (id 7): the same document;
      - the Dolby Atmos segment (id 9) and the Dolby Atmos Supplemental segment (id 10): as MediaInfoLib's reader takes them apart
        (File_DolbyAudioMetadata.cpp, BSD licence) - the fields it names, where it finds them; what it skips as unknown is written as 0.
    So a program that reads the chunk as MediaInfo does finds every setting. Whether Dolby's own tools take it has NOT been tried here
    (nothing of Dolby's can be run here): the Atmos tab has a tick box to leave the chunk out, and the Mastering Console can always set
    everything again. parse() reads the same layout back, for the tests and for anyone who wants to look at a file.

    Pure: no project, no engine. */
namespace dbmd
{
/** A binaural render mode as the chunk has it (NOT fermata's own order: binaural::Mode is Off, Near, Mid, Far). */
enum RenderMode : int { ModeOff = 0, ModeNear = 1, ModeFar = 2, ModeMid = 3 };
/** How 5.1 is made (the chunk's "warp mode") and how stereo is made from it. */
enum WarpMode : int { WarpDirect = 0, WarpDirectRoomBalance = 1, WarpProLogicIIx = 2, WarpLoRo = 3 };
enum Downmix5to2 : int { DownNotIndicated = 0, DownLoRo = 1, DownLtRtProLogic = 2, DownLtRtProLogicII = 3 };
/** The layouts that have trims in the chunk, in its order. */
enum TrimConfig : int { Trim20 = 0, Trim51, Trim71, Trim212, Trim512, Trim712, Trim214, Trim514, Trim714, kTrimConfigs };

struct Trim
{
    bool automatic = true;
    float centreDb = 0.0f, surroundDb = 0.0f, heightDb = 0.0f;
    float overheadBalance = 0.0f, listenerBalance = 0.0f;        // -1 (back) .. +1 (front)
};

struct Settings
{
    juce::String createdWith { "Created with fermata" };          // (32 bytes at most)
    juce::String tool { "fermata" };                              // (64 bytes at most)
    int versionMajor = 0, versionMinor = 0, versionPatch = 0;
    int framesPerSecond = 2;                                      // the chunk's code: 1 = 23.976, 2 = 24, 3 = 25, 4 = 29.97 drop, 5 = 29.97, 6 = 30
    int warpMode = WarpLoRo;
    int downmix5to2 = DownLoRo;
    bool phase90 = false;
    Trim trims[kTrimConfigs];
    std::vector<int> renderModes;                                 // one RenderMode per channel of the file, in the file's order (the bed's channels first)
};

namespace detail
{
    constexpr juce::uint32 kVersion = 0x01000006u;                // 1.0.0.6, as EBU Tech 3285 Supplement 6
    constexpr juce::uint32 kSupplementalSync = 0xF8726FBDu;
    constexpr int kAtmosSegmentBytes = 248, kDigitalPlusBytes = 96;
    inline void le16 (juce::MemoryBlock& m, juce::uint16 v) { const juce::uint8 b[2] = { (juce::uint8) v, (juce::uint8) (v >> 8) }; m.append (b, 2); }
    inline void le32 (juce::MemoryBlock& m, juce::uint32 v) { const juce::uint8 b[4] = { (juce::uint8) v, (juce::uint8) (v >> 8), (juce::uint8) (v >> 16), (juce::uint8) (v >> 24) }; m.append (b, 4); }
    inline void f32 (juce::MemoryBlock& m, float v) { juce::uint32 u; std::memcpy (&u, &v, 4); le32 (m, u); }
    inline void bytes (juce::MemoryBlock& m, int n, juce::uint8 v = 0) { for (int i = 0; i < n; ++i) m.append (&v, 1); }
    inline void text (juce::MemoryBlock& m, const juce::String& s, int n)
    {
        const auto* u = s.toRawUTF8(); const int len = juce::jmin (n, (int) std::strlen (u));
        m.append (u, (size_t) len); bytes (m, n - len);
    }
    /** EBU 3285 s6, 3.3: the size, plus every byte of the payload, kept to a byte; the checksum is what brings the sum to 0. */
    inline juce::uint8 checksum (const juce::MemoryBlock& payload) noexcept
    {
        juce::uint32 c = (juce::uint32) payload.getSize();
        const auto* p = static_cast<const juce::uint8*> (payload.getData());
        for (size_t i = 0; i < payload.getSize(); ++i) c = (c + p[i]) & 0xFFu;
        return (juce::uint8) (((~c) + 1u) & 0xFFu);
    }
    inline void segment (juce::MemoryBlock& chunk, int id, const juce::MemoryBlock& payload)
    {
        const juce::uint8 i = (juce::uint8) id; chunk.append (&i, 1);
        le16 (chunk, (juce::uint16) payload.getSize());
        chunk.append (payload.getData(), payload.getSize());
        const juce::uint8 c = checksum (payload); chunk.append (&c, 1);
    }
    inline juce::uint8 balanceByte (float v) noexcept
    {
        const int amount = juce::jlimit (0, 127, juce::roundToInt (std::abs (v) * 127.0f));
        return (juce::uint8) ((v < 0.0f && amount > 0 ? 0x80 : 0) | amount);
    }
}

/** The chunk's payload (what goes after the 'dbmd' id and its size): a Dolby Digital Plus segment (5.1 with an LFE, Lo/Ro levels at -3 dB,
    nothing else said), the Dolby Atmos segment, the Dolby Atmos Supplemental segment, and the end marker. */
inline juce::MemoryBlock build (const Settings& s)
{
    using namespace detail;
    juce::MemoryBlock chunk;
    le32 (chunk, kVersion);
    {   // Dolby Digital Plus (id 7): what a 5.1 downmix of the programme is, in the words of that codec
        juce::MemoryBlock p;
        bytes (p, 1);                                             // program_id
        bytes (p, 1, (juce::uint8) ((1 << 6) | (0 << 3) | 7));     // program_info: LFE on, complete main, 3/2
        bytes (p, 2);
        bytes (p, 1, (juce::uint8) ((1 << 4) | (1 << 2) | 0));     // surround_config: centre and surround mix levels -4.5 / -6 dB class, not Dolby Surround
        bytes (p, 1, (juce::uint8) ((1 << 5) | 31));               // dialnorm_info: the original bitstream, dialnorm -31 (nothing turned down)
        bytes (p, 1);                                             // langcod
        bytes (p, 1);                                             // audio_prod_info
        bytes (p, 1, (juce::uint8) ((4 << 3) | 4));                // ext_bsi1_word1: Lo/Ro centre and surround -3 dB
        bytes (p, 1, (juce::uint8) ((4 << 3) | 4));                // ext_bsi1_word2: no preferred downmix; Lt/Rt centre and surround -3 dB
        bytes (p, 1);                                             // ext_bsi2_word1
        bytes (p, 3);
        bytes (p, 1); bytes (p, 1);                                // compr1, dynrng1: no compression profile
        bytes (p, 3);
        bytes (p, 1);                                             // ddplus_info1: an independent stream
        bytes (p, 5);
        le16 (p, 0);                                              // datarate: not said
        bytes (p, kDigitalPlusBytes - (int) p.getSize());
        segment (chunk, 7, p);
    }
    {   // Dolby Atmos (id 9)
        juce::MemoryBlock p;
        text (p, s.createdWith, 32);
        text (p, s.tool, 64);
        bytes (p, 1, (juce::uint8) juce::jlimit (0, 255, s.versionMajor)); bytes (p, 1, (juce::uint8) juce::jlimit (0, 255, s.versionMinor)); bytes (p, 1, (juce::uint8) juce::jlimit (0, 255, s.versionPatch));
        bytes (p, 12);
        bytes (p, 1, (juce::uint8) (juce::jlimit (0, 15, s.framesPerSecond) & 0x0F));
        bytes (p, 1, 0xFF); bytes (p, 1); le32 (p, 0);            // first action time: none
        bytes (p, 21);
        bytes (p, 1, (juce::uint8) (((juce::jlimit (0, 7, s.downmix5to2) & 7) << 4) | (s.phase90 ? 1 : 0)));
        bytes (p, 12);
        bytes (p, 1, (juce::uint8) (juce::jlimit (0, 7, s.warpMode) & 7));
        bytes (p, 15);
        bytes (p, kAtmosSegmentBytes - (int) p.getSize());
        segment (chunk, 9, p);
    }
    {   // Dolby Atmos Supplemental (id 10): the trims, and for every channel of the file whether its trim counts and its binaural render mode
        juce::MemoryBlock p;
        le32 (p, kSupplementalSync);
        const int n = juce::jlimit (0, 128, (int) s.renderModes.size());
        le16 (p, (juce::uint16) n);
        bytes (p, 1);
        for (int c = 0; c < kTrimConfigs; ++c)
        {
            const auto& t = s.trims[c];
            bytes (p, 1, (juce::uint8) (t.automatic ? 1 : 0));
            if (t.automatic) { bytes (p, 14); continue; }
            f32 (p, t.centreDb); f32 (p, t.surroundDb); f32 (p, t.heightDb);
            bytes (p, 1, balanceByte (t.overheadBalance)); bytes (p, 1, balanceByte (t.listenerBalance));
        }
        bytes (p, n);                                             // object_trim: every channel's trim applies
        for (int i = 0; i < n; ++i) bytes (p, 1, (juce::uint8) (juce::jlimit (0, 4, s.renderModes[(size_t) i]) & 7));
        segment (chunk, 10, p);
    }
    bytes (chunk, 1);                                             // the end of the segments
    return chunk;
}

/** Reads a chunk's payload back, as MediaInfoLib reads one. False (and why) when it is not such a chunk; a bad checksum is a reason. */
inline bool parse (const void* data, size_t size, Settings& out, juce::String& why)
{
    const auto* p = static_cast<const juce::uint8*> (data);
    auto u16 = [&] (size_t at) { return (juce::uint32) p[at] | ((juce::uint32) p[at + 1] << 8); };
    auto u32 = [&] (size_t at) { return (juce::uint32) p[at] | ((juce::uint32) p[at + 1] << 8) | ((juce::uint32) p[at + 2] << 16) | ((juce::uint32) p[at + 3] << 24); };
    out = Settings(); out.createdWith.clear(); out.tool.clear();
    if (size < 5) { why = "too short"; return false; }
    if ((u32 (0) >> 24) > 1) { why = "a version this reader does not know"; return false; }
    size_t at = 4; bool atmos = false, extra = false;
    while (at < size)
    {
        const int id = p[at++];
        if (id == 0) break;
        if (at + 2 > size) { why = "a segment's size is cut off"; return false; }
        const size_t len = u16 (at); at += 2;
        if (at + len + 1 > size) { why = "a segment runs past the end"; return false; }
        juce::MemoryBlock payload (p + at, len);
        if (detail::checksum (payload) != p[at + len]) { why = "segment " + juce::String (id) + ": the checksum is wrong"; return false; }
        const auto* q = p + at;
        if (id == 9 && len >= 168)
        {
            atmos = true;
            auto textAt = [q] (int from, int most)                 // (up to the first zero byte, or all of the field)
            {
                int n = 0; while (n < most && q[from + n] != 0) ++n;
                return juce::String::fromUTF8 ((const char*) q + from, n);
            };
            out.createdWith = textAt (0, 32);
            out.tool = textAt (32, 64);
            out.versionMajor = q[96]; out.versionMinor = q[97]; out.versionPatch = q[98];
            out.framesPerSecond = q[111] & 0x0F;
            out.downmix5to2 = (q[139] >> 4) & 7; out.phase90 = (q[139] & 3) != 0;
            out.warpMode = q[152] & 7;
        }
        else if (id == 10 && len >= 7 + 9 * 15)
        {
            if (u32 (at) != detail::kSupplementalSync) { why = "the supplemental segment does not start as it should"; return false; }
            extra = true;
            const int n = (int) u16 (at + 4);
            if (len < (size_t) (7 + 9 * 15 + 2 * n)) { why = "the supplemental segment is too short for its channels"; return false; }
            const auto* t = q + 7;
            for (int c = 0; c < kTrimConfigs; ++c, t += 15)
            {
                auto& tr = out.trims[c];
                tr.automatic = (t[0] & 1) != 0;
                if (tr.automatic) continue;
                auto f = [&] (int o) { float v; std::memcpy (&v, t + o, 4); return v; };
                tr.centreDb = f (1); tr.surroundDb = f (5); tr.heightDb = f (9);
                auto bal = [] (juce::uint8 b) { const float v = (float) (b & 0x7F) / 127.0f; return (b & 0x80) != 0 ? -v : v; };
                tr.overheadBalance = bal (t[13]); tr.listenerBalance = bal (t[14]);
            }
            const auto* modes = q + 7 + 9 * 15 + n;
            for (int i = 0; i < n; ++i) out.renderModes.push_back (modes[i] & 7);
        }
        at += len + 1;
    }
    if (! atmos || ! extra) { why = "it has no Dolby Atmos segments"; return false; }
    return true;
}
} // namespace dbmd
} // namespace td
