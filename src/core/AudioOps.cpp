#include "AudioOps.h"
#include "Workers.h"
#include <mutex>
#include <set>
#include "Dither.h"
#include "AudioFormats.h"
#include "WavRepair.h"

namespace td { namespace audioops
{
std::unique_ptr<juce::AudioFormatReader> openReader (juce::AudioFormatManager& fm, const juce::File& f)
{
    return std::unique_ptr<juce::AudioFormatReader> (fm.createReaderFor (f));
}

bool readRange (juce::AudioFormatReader& r, juce::int64 start, juce::int64 n, std::vector<std::vector<float>>& out)
{
    const int nc = (int) r.numChannels;
    out.assign ((size_t) nc, std::vector<float> ((size_t) juce::jmax ((juce::int64) 0, n), 0.0f));
    if (n <= 0 || nc < 1) return n <= 0;
    const juce::int64 s = juce::jmax ((juce::int64) 0, start), e = juce::jmin (r.lengthInSamples, start + n);
    if (e <= s) return true;
    std::vector<float*> ptrs ((size_t) nc);
    constexpr int block = 1 << 16;
    for (juce::int64 pos = s; pos < e; pos += block)
    {
        const int cnt = (int) juce::jmin ((juce::int64) block, e - pos);
        for (int c = 0; c < nc; ++c) ptrs[(size_t) c] = out[(size_t) c].data() + (pos - start);
        if (! r.read (ptrs.data(), nc, pos, cnt)) return false;
    }
    return true;
}

/** A name that is not used by a file AND has not been handed out before in this run. (Several new files are named first and written later, e.g. the pieces of one
    fix on either side of an edit point: they must not all get the same name just because none of them exists yet.) */
juce::File uniqueFile (const juce::File& wanted)
{
    static std::mutex lock; static std::set<juce::String> handedOut;
    const std::lock_guard<std::mutex> g (lock);
    auto taken = [&] (const juce::File& f) { return f.exists() || handedOut.count (f.getFullPathName().toLowerCase()) > 0; };
    juce::File result = wanted;
    if (taken (wanted))
    {
        const auto base = wanted.getFileNameWithoutExtension(), ext = wanted.getFileExtension();
        for (int i = 2; i < 100000; ++i)
        {
            auto f = wanted.getParentDirectory().getChildFile (base + " (" + juce::String (i) + ")" + ext);
            if (! taken (f)) { result = f; break; }
        }
    }
    handedOut.insert (result.getFullPathName().toLowerCase());
    return result;
}

std::unique_ptr<juce::AudioFormatWriter> makeWavWriter (const juce::File& f, double sr, int numChannels, bool floatData, const WavMetadata* metadata)
{
    f.getParentDirectory().createDirectory();
    f.deleteFile();                                  // (a file stream opens an existing file at its END: a new WAV would be added to the old one)
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (f);
    if (static_cast<juce::FileOutputStream*> (stream.get())->failedToOpen()) return nullptr;
    auto opts = juce::AudioFormatWriterOptions().withSampleRate (sr).withNumChannels (numChannels).withBitsPerSample (floatData ? 32 : 24)
                    .withSampleFormat (floatData ? juce::AudioFormatWriterOptions::SampleFormat::floatingPoint : juce::AudioFormatWriterOptions::SampleFormat::integral);
    if (metadata != nullptr && ! metadata->empty()) opts = opts.withMetadataValues (*metadata);
    return wav.createWriterFor (stream, opts);
}

WavMetadata cueMarkers (const std::vector<std::pair<juce::int64, juce::String>>& markers)
{
    WavMetadata m;
    if (markers.empty()) return m;
    m["NumCuePoints"] = juce::String ((int) markers.size());
    m["NumCueLabels"] = juce::String ((int) markers.size());
    for (size_t i = 0; i < markers.size(); ++i)
    {
        const auto n = juce::String ((int) i), id = juce::String ((int) i + 1);               // (identifiers start at 1: some programs ignore a marker 0)
        m["Cue" + n + "Identifier"] = id;
        m["Cue" + n + "Order"] = n;
        m["Cue" + n + "Offset"] = juce::String (juce::jmax ((juce::int64) 0, markers[i].first));
        m["Cue" + n + "BlockStart"] = "0";
        m["Cue" + n + "ChunkStart"] = "0";
        m["CueLabel" + n + "Identifier"] = id;
        m["CueLabel" + n + "Text"] = markers[i].second;
    }
    return m;
}

bool writeWav (const juce::File& f, const std::vector<std::vector<float>>& ch, double sr, bool floatData)
{
    if (ch.empty()) return false;
    auto w = makeWavWriter (f, sr, (int) ch.size(), floatData);
    if (w == nullptr) return false;
    std::vector<const float*> ptrs; for (auto& c : ch) ptrs.push_back (c.data());
    DitherOut dout (*w, ! floatData);
    const bool ok = dout.write (ptrs.data(), (int) ch.size(), (int) ch[0].size());
    w.reset();
    if (! ok || checkWrittenLength (nullptr, f, (juce::int64) ch[0].size()).isNotEmpty()) { f.deleteFile(); return false; }     // (a short file is worse than none: whoever asked is told)
    return true;
}

juce::String checkWrittenLength (juce::AudioFormatManager* fm, const juce::File& f, juce::int64 frames)
{
    auto holds = [&] (juce::int64 n) { return f.getFileName() + " holds " + juce::String (n) + " of the " + juce::String (frames) + " samples that were written to it: the drive did not take all of it (is it full?)."; };
    if (f.hasFileExtension ("wav;wave;bwf;rf64"))
    {
        const auto r = wavrepair::inspect (f, false);                 // (looks only; its 'frames' is what the bytes hold, 'wasBroken' that the header claims more)
        if (! r.ok) return f.getFileName() + " could not be read back after it was written (is the drive full, or gone?).";
        if (r.wasBroken || r.frames != frames) return holds (r.frames);
        return {};
    }
    juce::AudioFormatManager own;
    if (fm == nullptr) { registerAudioFormats (own); fm = &own; }
    auto rd = openReader (*fm, f);
    if (rd == nullptr) return f.getFileName() + " could not be read back after it was written (is the drive full, or gone?).";
    if (rd->lengthInSamples != frames) return holds (rd->lengthInSamples);
    if (! rd->usesFloatingPointData && f.hasFileExtension ("aif;aiff;aifc"))              // uncompressed: the file is at least as long as its audio
    {
        const auto payload = frames * (juce::int64) rd->numChannels * (juce::int64) (rd->bitsPerSample / 8);
        if (f.getSize() < payload) return holds (f.getSize() / juce::jmax ((juce::int64) 1, (juce::int64) rd->numChannels * (juce::int64) (rd->bitsPerSample / 8)));
    }
    return {};
}

struct CheckedAudioFile::Forwarder : public juce::OutputStream
{
    explicit Forwarder (CheckedAudioFile& o) : owner (o) {}
    void flush() override { if (owner.out != nullptr) owner.out->flush(); }
    bool setPosition (juce::int64 p) override { return owner.out != nullptr && owner.out->setPosition (p); }
    juce::int64 getPosition() override { return owner.out != nullptr ? owner.out->getPosition() : 0; }
    bool write (const void* d, size_t n) override
    {
        if (owner.out == nullptr) return false;
        const bool ok = owner.out->write (d, n);
        owner.maxPos = juce::jmax (owner.maxPos, owner.out->getPosition());
        return ok;
    }
    CheckedAudioFile& owner;
};

CheckedAudioFile::CheckedAudioFile (const juce::File& f) : file (f), out (std::make_unique<juce::FileOutputStream> (f))
{
    if (! out->failedToOpen()) { out->setPosition (0); out->truncate(); }          // (a file stream opens an existing file at its end)
}
CheckedAudioFile::~CheckedAudioFile() = default;
std::unique_ptr<juce::OutputStream> CheckedAudioFile::stream() { return std::make_unique<Forwarder> (*this); }
juce::String CheckedAudioFile::finish()
{
    if (out == nullptr) return "Could not write " + file.getFileName() + ".";
    out->flush();
    const bool failed = out->getStatus().failed(); const auto why = out->getStatus().getErrorMessage();
    out.reset();                                                                   // (closed: the file can be renamed over or deleted now)
    if (failed) return "Could not write " + file.getFileName() + ": " + why;
    if (file.getSize() != maxPos) return file.getFileName() + " is " + juce::String (file.getSize()) + " bytes on the disk but " + juce::String (maxPos) + " were written to it: the drive did not take all of it (is it full?).";
    return {};
}

bool exportRange (juce::AudioFormatManager& fm, const juce::File& src, juce::int64 fileStart, juce::int64 a, juce::int64 b, const juce::File& dest, juce::String& error,
                  bool keepFloat, const WavMetadata* metadata)
{
    auto rd = openReader (fm, src);
    if (rd == nullptr) { error = "Could not read " + src.getFileName(); return false; }
    auto w = makeWavWriter (dest, rd->sampleRate, (int) rd->numChannels, keepFloat && rd->usesFloatingPointData, metadata);
    if (w == nullptr) { error = "Could not create " + dest.getFullPathName(); return false; }
    constexpr juce::int64 block = 1 << 17;
    std::vector<std::vector<float>> ch;
    for (juce::int64 pos = a; pos < b; pos += block)
    {
        const auto n = juce::jmin (block, b - pos);
        if (! readRange (*rd, pos - fileStart, n, ch)) { error = "Could not read " + src.getFileName(); w.reset(); dest.deleteFile(); return false; }
        std::vector<const float*> p; for (auto& c : ch) p.push_back (c.data());
        if (! w->writeFromFloatArrays (p.data(), (int) p.size(), (int) n)) { error = "Could not write " + dest.getFileName() + " (is the disk full?)"; w.reset(); dest.deleteFile(); return false; }
    }
    w.reset();                                    // closed: no file stays open, so another program can open and overwrite it
    rd.reset();
    if (const auto e = checkWrittenLength (&fm, dest, b - a); e.isNotEmpty()) { error = e; dest.deleteFile(); return false; }
    return true;
}

bool joinToStereo (juce::AudioFormatManager& fm, const juce::File& left, juce::int64 leftStart, const juce::File& right, juce::int64 rightStart,
                   juce::int64 from, juce::int64 to, const juce::File& dest, juce::String& error, const std::function<bool()>& keepGoing)
{
    std::unique_ptr<juce::AudioFormatReader> rl, rr;
    if (left != juce::File())  { rl = openReader (fm, left);  if (rl == nullptr) { error = "Could not read " + left.getFileName() + ".";  return false; } }
    if (right != juce::File()) { rr = openReader (fm, right); if (rr == nullptr) { error = "Could not read " + right.getFileName() + "."; return false; } }
    if (rl == nullptr && rr == nullptr) { error = "There is no audio to join."; return false; }
    if (rl != nullptr && rr != nullptr && std::abs (rl->sampleRate - rr->sampleRate) > 0.5)
    {
        error = left.getFileName() + " is at " + juce::String (rl->sampleRate, 0) + " Hz but " + right.getFileName() + " is at " + juce::String (rr->sampleRate, 0) + " Hz.";
        return false;
    }
    if (to <= from) { error = "There is no audio to join."; return false; }
    const double sr = rl != nullptr ? rl->sampleRate : rr->sampleRate;
    const bool floatData = (rl != nullptr && rl->usesFloatingPointData) || (rr != nullptr && rr->usesFloatingPointData);
    const bool reduces = (rl != nullptr && ! rl->usesFloatingPointData && rl->bitsPerSample > 24) || (rr != nullptr && ! rr->usesFloatingPointData && rr->bitsPerSample > 24);
    auto w = makeWavWriter (dest, sr, 2, floatData);
    if (w == nullptr) { error = "Could not create " + dest.getFullPathName() + "."; return false; }
    DitherOut dout (*w, reduces);
    constexpr juce::int64 block = 1 << 16;
    std::vector<std::vector<float>> ch;
    std::vector<float> L, R;
    auto fail = [&] (const juce::String& e) { w.reset(); dest.deleteFile(); error = e; return false; };
    for (juce::int64 pos = from; pos < to; pos += block)
    {
        if (keepGoing && ! keepGoing()) return fail ("Cancelled.");
        const auto n = juce::jmin (block, to - pos);
        L.assign ((size_t) n, 0.0f); R.assign ((size_t) n, 0.0f);
        if (rl != nullptr)
        {
            if (! readRange (*rl, pos - leftStart, n, ch)) return fail ("Could not read " + left.getFileName() + ".");
            if (! ch.empty()) std::copy (ch[0].begin(), ch[0].begin() + (long) juce::jmin ((juce::int64) ch[0].size(), n), L.begin());
        }
        if (rr != nullptr)
        {
            if (! readRange (*rr, pos - rightStart, n, ch)) return fail ("Could not read " + right.getFileName() + ".");
            if (! ch.empty()) std::copy (ch[0].begin(), ch[0].begin() + (long) juce::jmin ((juce::int64) ch[0].size(), n), R.begin());
        }
        const float* p[2] = { L.data(), R.data() };
        if (! dout.write (p, 2, (int) n)) return fail ("Could not write " + dest.getFileName() + " (is the disk full?).");
    }
    w.reset();                                    // closed: the length check reads it back
    if (const auto e = checkWrittenLength (&fm, dest, to - from); e.isNotEmpty()) { dest.deleteFile(); error = e; return false; }
    return true;
}

juce::String checkReplacement (juce::AudioFormatManager& fm, const juce::File& f, juce::int64 frames, int channels, double rate)
{
    if (! f.existsAsFile()) return "The file " + f.getFileName() + " is missing.";
    auto rd = openReader (fm, f);
    if (rd == nullptr) return "The file " + f.getFileName() + " could not be read as audio.";
    if ((int) rd->numChannels != channels) return f.getFileName() + " has " + juce::String ((int) rd->numChannels) + " channel(s) but " + juce::String (channels) + " were sent out.";
    if (std::abs (rd->sampleRate - rate) > 0.5) return f.getFileName() + " is at " + juce::String (rd->sampleRate, 0) + " Hz but it was sent out at " + juce::String (rate, 0) + " Hz.";
    if (rd->lengthInSamples != frames) return f.getFileName() + " is " + juce::String (rd->lengthInSamples) + " samples long but it must stay " + juce::String (frames) + " (the length must not change).";
    return {};
}

bool spliceFile (juce::AudioFormatManager& fm, const juce::File& src, const juce::File& repl, juce::int64 s0, juce::int64 s1, const juce::File& dest, double xfadeSec, juce::String& error)
{
    auto rs = openReader (fm, src); auto rr = openReader (fm, repl);
    if (rs == nullptr || rr == nullptr) { error = "Could not read the audio."; return false; }
    if (rs->numChannels != rr->numChannels) { error = "The corrected file has a different number of channels."; return false; }
    // 4.2.34 (the whole-program check, files that leave and come back): the corrected file must be WHOLE, and stay as it is while it is read.
    // It is read straight from Processing Media, where the other program may be saving it at this very moment: its header is written first and
    // says how long the file will be, and a reader gives silence, without a word, for whatever is not on the disk yet. So a re-link made while
    // the other program was still writing put silence into the take, from wherever the writing had got to. (A piece of an edit never had this:
    // it plays a COPY of the corrected file, and the copy is checked header against bytes.) Now: a WAV whose header says more than the file
    // holds is refused here, and so is one whose size or time has changed by the time the new file is written.
    const auto notWhole = [&repl] (const char* what) { return "The corrected file " + repl.getFileName() + " " + what + " (is the other program still saving it?). Nothing was changed: try again in a moment."; };
    const auto replSize = repl.getSize(); const auto replTime = repl.getLastModificationTime();
    if (repl.hasFileExtension ("wav;wave;bwf;rf64"))
        if (const auto look = wavrepair::inspect (repl, false); look.ok && look.wasBroken) { error = notWhole ("is not whole yet"); return false; }
    // (4.2.34) and the new file is in the take's own format: a take in 32-bit float stays in 32-bit float. It was always written as 24-bit, so
    // re-linking one corrected stretch turned the WHOLE of an imported float take into 24-bit, with everything above full scale cut flat.
    auto w = makeWavWriter (dest, rs->sampleRate, (int) rs->numChannels, rs->usesFloatingPointData);
    if (w == nullptr) { error = "Could not create " + dest.getFullPathName(); return false; }
    const auto xf = juce::jmax ((juce::int64) 1, (juce::int64) std::llround (xfadeSec * rs->sampleRate));
    constexpr juce::int64 block = 1 << 17;
    std::vector<std::vector<float>> a, b;
    for (juce::int64 pos = 0; pos < rs->lengthInSamples; pos += block)
    {
        const auto n = juce::jmin (block, rs->lengthInSamples - pos);
        if (! readRange (*rs, pos, n, a)) { error = "Could not read the audio."; w.reset(); dest.deleteFile(); return false; }
        if (pos + n > s0 && pos < s1)
        {
            // (3.46.1: a corrected file that cannot be read here is an error - it used to be passed over, and silence went into the new file in its place)
            if (! readRange (*rr, pos - s0, n, b)) { error = "Could not read the corrected file " + repl.getFileName() + "."; w.reset(); dest.deleteFile(); return false; }
            for (juce::int64 i = 0; i < n; ++i)
            {
                const auto t = pos + i;
                if (t < s0 || t >= s1) continue;
                const auto d = juce::jmin (t - s0, s1 - 1 - t);
                const float wt = d >= xf ? 1.0f : (float) (d + 1) / (float) (xf + 1);
                for (size_t c = 0; c < a.size(); ++c) a[c][(size_t) i] = a[c][(size_t) i] * (1.0f - wt) + b[c][(size_t) i] * wt;
            }
        }
        std::vector<const float*> p; for (auto& c : a) p.push_back (c.data());
        if (! w->writeFromFloatArrays (p.data(), (int) p.size(), (int) n)) { error = "Could not write " + dest.getFileName() + " (is the disk full?)"; w.reset(); dest.deleteFile(); return false; }
    }
    const auto frames = rs->lengthInSamples;
    w.reset(); rs.reset(); rr.reset();
    if (repl.getSize() != replSize || repl.getLastModificationTime() != replTime) { error = notWhole ("changed while it was being read"); dest.deleteFile(); return false; }
    if (const auto e = checkWrittenLength (&fm, dest, frames); e.isNotEmpty()) { error = e; dest.deleteFile(); return false; }
    return true;
}

/** A box small enough to be round 'the click itself' (250 ms or less) that reaches down into the bass: lost samples inside it are put back before the box is treated (turning the
    box down, or rebuilding it, cannot do that: the music on the two sides of the jump no longer lines up in time, which is the low half of the click). Not when the strength
    is 0: nothing is to be changed. */
bool boxRoundClick (const FixSpec& spec, double sr, long a, long b)
{
    return spec.kind == FixSpec::Kind::Patch && spec.repair.mode != RepairMode::Gain && spec.repair.strength > 0.0 && spec.f0 <= 1000.0 && b - a <= (long) (0.25 * sr);
}

bool findsLost (const FixSpec& spec, double sr, juce::int64 s0, juce::int64 s1)
{
    return spec.kind == FixSpec::Kind::Declick || boxRoundClick (spec, sr, 0, (long) (s1 - s0));
}

juce::int64 lostReach (double sr) { return (juce::int64) std::ceil (0.5 * sr) + 64; }

std::vector<FixSpec::Lost> findLost (const std::vector<std::vector<float>>& tracks, double sr, long s0, long s1, double sensitivity)
{
    std::vector<const std::vector<float>*> tp; for (auto& t : tracks) tp.push_back (&t);
    std::vector<FixSpec::Lost> out;
    for (auto& f : LostSamples::find (tp, s0, s1, sensitivity, sr)) out.push_back ({ (juce::int64) f.at - s0, f.lost });
    return out;
}

/** The background denoiser on one channel's box [a, b) with the profile given: the stretch with 6 s before and 2 s after as context, the profile limited
    to the box's pitch range (feathered a quarter of an octave inside it), the result faded in and out over 100 ms (less for a short box) at the box's ends.
    A long box is done in pieces with context (15 s, with 6 s before and 2 s after, as denoise::processChannel does; a box of up to 15 s is one piece, as
    before): in one go the analysis took about 100 bytes a sample, so a box over a 10-minute piece at 96 kHz needed some 6 GB a channel. */
static void denoiseBox (std::vector<float>& x, double sr, long a, long b, double f0, double f1, const FixSpec& spec, const denoise::Profile& profIn)
{
    if (! profIn.valid() || std::abs (profIn.sampleRate - sr) > 0.5 || b - a < 16) return;
    denoise::Profile prof = profIn;
    const int bins = (int) prof.psd.size();
    prof.weight.assign ((size_t) bins, 0.0f);
    for (int k = 0; k < bins; ++k) { const double f = (double) k * sr / prof.fftSize; if (f >= f0 && f <= f1) prof.weight[(size_t) k] = 1.0f; }
    bool any = false; for (auto w : prof.weight) any = any || w > 0.0f;
    if (! any) return;
    denoise::featherProfile (prof, 0.25);
    const long L = (long) x.size();
    a = juce::jlimit (0L, L, a); b = juce::jlimit (a, L, b);
    if (b - a < 16) return;
    const long c0 = juce::jmax (0L, a - (long) (6.0 * sr)), c1 = juce::jmin (L, b + (long) (2.0 * sr));
    const denoise::Params& p = spec.dn;
    std::vector<float> out ((size_t) (b - a), 0.0f);                              // (only the box is kept: the context is read, not changed)
    long at = c0;                                                                 // where the next sample processChannel hands over belongs
    denoise::processChannel (prof, p, {}, (juce::int64) (c1 - c0),
                             [&x, c0] (juce::int64 start, int n, float* dst) { std::copy_n (x.data() + c0 + start, n, dst); },
                             [&out, &at, a, b] (const float* src, int n)
                             {
                                 for (int i = 0; i < n; ++i, ++at) if (at >= a && at < b) out[(size_t) (at - a)] = src[i];
                             });
    const long xf = juce::jmin ((long) (0.1 * sr), (b - a) / 4);
    for (long n = a; n < b; ++n)
    {
        double w = 1.0;
        if (xf > 0) w = juce::jmin (1.0, (double) (n - a) / (double) xf, (double) (b - 1 - n) / (double) xf);
        w = 0.5 - 0.5 * std::cos (w * juce::MathConstants<double>::pi);
        const float xv = x[(size_t) n], yv = out[(size_t) (n - a)];
        x[(size_t) n] = xv + (float) w * (yv - xv);
    }
}

void addClip (std::vector<std::vector<float>>& chans, juce::int64 at, const std::vector<std::vector<float>>& clip, double gainDb, double sr)
{
    if (chans.empty() || clip.empty()) return;
    const juce::int64 n = (juce::int64) clip[0].size();
    if (n <= 0) return;
    const float g = (float) juce::Decibels::decibelsToGain (gainDb, -200.0);
    const juce::int64 fade = juce::jlimit ((juce::int64) 1, juce::jmax ((juce::int64) 1, n / 4), (juce::int64) std::llround (0.002 * sr));
    auto shape = [n, fade] (juce::int64 i)                                    // 2 ms raised-cosine fades at the clip's two ends
    {
        const juce::int64 d = juce::jmin (i, n - 1 - i);
        if (d >= fade) return 1.0f;
        return (float) (0.5 - 0.5 * std::cos (juce::MathConstants<double>::pi * (double) (d + 1) / (double) (fade + 1)));
    };
    const bool average = chans.size() == 1 && clip.size() > 1;
    for (size_t c = 0; c < chans.size(); ++c)
    {
        auto& x = chans[c];
        const juce::int64 L = (juce::int64) x.size();
        const juce::int64 i0 = juce::jmax ((juce::int64) 0, -at), i1 = juce::jmin (n, L - at);
        for (juce::int64 i = i0; i < i1; ++i)
        {
            float v;
            if (average) { v = 0.0f; for (auto& cc : clip) v += i < (juce::int64) cc.size() ? cc[(size_t) i] : 0.0f; v /= (float) clip.size(); }
            else { const auto& cc = clip[juce::jmin (c, clip.size() - 1)]; v = i < (juce::int64) cc.size() ? cc[(size_t) i] : 0.0f; }
            x[(size_t) (at + i)] += g * shape (i) * v;
        }
    }
}

void resolvePaste (FixSpec& spec, const juce::Uuid& track)
{
    spec.pasteChannels = nullptr;
    if (spec.kind != FixSpec::Kind::Paste || spec.paste == nullptr) return;
    if (const auto* t = spec.paste->forTrack (track))
        spec.pasteChannels = std::shared_ptr<const std::vector<std::vector<float>>> (spec.paste, t);     // (aliases the consonant: no copy, kept alive with it)
}

/** 3.33.0: keeps only the part of a fix that a soft selection lets through: 'after' = before + mask x (after - before), worked out in a short-time spectrum
    (a Hann window, three quarters overlapped, which adds up exactly: where the mask is 1 everywhere the fix is kept to the sample). Each channel on its own. */
static void keepMasked (const std::vector<std::vector<float>>& before, std::vector<std::vector<float>>& after, double sr, long s0, long s1, const FixSpec& spec)
{
    const auto& m = *spec.mask;
    const int N = sr > 64000.0 ? 4096 : 2048, hop = N / 4, bins = N / 2 + 1;
    std::vector<double> w ((size_t) N);
    for (int k = 0; k < N; ++k) w[(size_t) k] = 0.5 - 0.5 * std::cos (2.0 * juce::MathConstants<double>::pi * (double) k / (double) N);     // (periodic: the overlaps add up to 1.5)
    std::vector<double> frame ((size_t) N), back ((size_t) N); std::vector<std::complex<double>> X ((size_t) bins);
    std::vector<float> gain ((size_t) bins);
    for (size_t c = 0; c < after.size() && c < before.size(); ++c)
    {
        auto& y = after[c]; const auto& x = before[c];
        const long L = (long) juce::jmin (y.size(), x.size());
        const long lo = juce::jmax (0L, s0 - N), hi = juce::jmin (L, s1 + N);           // (a fix changes its box and a little round it: its own fades)
        if (hi - lo < 2) continue;
        std::vector<double> d ((size_t) (hi - lo)), out ((size_t) (hi - lo), 0.0);
        bool any = false;
        for (long n = lo; n < hi; ++n) { d[(size_t) (n - lo)] = (double) y[(size_t) n] - (double) x[(size_t) n]; any = any || d[(size_t) (n - lo)] != 0.0; }
        if (! any) continue;
        for (long fs = lo - N + hop; fs < hi; fs += hop)
        {
            bool live = false;
            for (int k = 0; k < N; ++k) { const long n = fs + k; frame[(size_t) k] = n >= lo && n < hi ? d[(size_t) (n - lo)] * w[(size_t) k] : 0.0; live = live || frame[(size_t) k] != 0.0; }
            if (! live) continue;
            const double tc = ((double) (fs + N / 2 - s0) + (double) spec.maskLead) / sr;        // the middle of the frame, in the mask's time
            bool none = true;
            for (int b = 0; b < bins; ++b) { gain[(size_t) b] = m.at (tc, (double) b * sr / (double) N); none = none && gain[(size_t) b] <= 0.0f; }
            if (none) continue;
            denoise::detail::realForward (frame.data(), N, X.data());
            for (int b = 0; b < bins; ++b) X[(size_t) b] *= (double) gain[(size_t) b];
            denoise::detail::realInverse (X.data(), N, back.data());
            for (int k = 0; k < N; ++k) { const long n = fs + k; if (n >= lo && n < hi) out[(size_t) (n - lo)] += back[(size_t) k] * w[(size_t) k] / 1.5; }
        }
        for (long n = lo; n < hi; ++n) y[(size_t) n] = (float) ((double) x[(size_t) n] + out[(size_t) (n - lo)]);
    }
}

void applyFix (std::vector<std::vector<float>>& chans, double sr, long s0, long s1, const FixSpec& spec, long xfade)
{
    if (spec.mask != nullptr && spec.mask->valid() && (spec.kind == FixSpec::Kind::Patch || spec.kind == FixSpec::Kind::Denoise || spec.kind == FixSpec::Kind::Dehum)
        && (spec.lostKnown ? spec.lost.empty() : ! findsLost (spec, sr, s0, s1)))
    {   // 3.33.0: a soft selection - the fix on its box, then only what the mask lets through (not with lost samples to put back: they move the timing)
        const auto before = chans;
        FixSpec plain = spec; plain.mask = nullptr;
        applyFix (chans, sr, s0, s1, plain, xfade);
        keepMasked (before, chans, sr, s0, s1, spec);
        return;
    }
    if (spec.kind == FixSpec::Kind::Patch && spec.repair.mode == RepairMode::Attenuate && spec.repair.consonant && spec.repair.consonantKeep > 0.0)
    {   // 4.2.25 (asked for on 18 December 2026: "use the 'Consonants' engine ... to lower/boost the volume of the selected consonant across the multitrack ...
        // the 's' at the end of the piece is too loud, I want to quieten it without it doing the whole selected square, just quietening the consonant inside
        // it"): the consonant in the box quieter or louder. The stray-consonant ReTouch takes it out at full strength - what it takes out IS the consonant (what
        // Copy consonant keeps: consonants::extract) - and that much of it goes back: so many times what was taken out. The vowel and the room under it are
        // what the ReTouch left, as they were; where the ReTouch changed nothing (outside its box) nothing changes here. Nothing is moved in time.
        const auto before = chans;
        FixSpec out = spec; out.repair.consonantKeep = 0.0; out.repair.strength = 1.0; out.lostKnown = true; out.lost.clear();
        applyFix (chans, sr, s0, s1, out, xfade);
        const float g = (float) spec.repair.consonantKeep;
        for (size_t c = 0; c < chans.size() && c < before.size(); ++c)
            for (size_t n = 0; n < chans[c].size() && n < before[c].size(); ++n) chans[c][n] += g * (before[c][n] - chans[c][n]);
        return;
    }
    if (spec.kind == FixSpec::Kind::Paste)                                      // a kept consonant, added on top from s0 (s0 may be outside the audio: only the overlap)
    {
        juce::ignoreUnused (s1, xfade);
        if (spec.pasteChannels != nullptr) addClip (chans, (juce::int64) s0, *spec.pasteChannels, spec.pasteGainDb, sr);
        return;
    }
    int lostDone = -1;
    if (! chans.empty() && findsLost (spec, sr, s0, s1))
    {
        // lost samples first: one event on every channel (and every track), put back the same way everywhere
        const long L = (long) chans[0].size(); const long a = juce::jlimit (0L, L, s0), b = juce::jlimit (0L, L, s1);
        std::vector<LostSamples::Splice> sp;
        if (spec.lostKnown) { for (auto& l : spec.lost) { const auto at = (juce::int64) s0 + l.at; if (at > 8 && at < (juce::int64) L - 8) sp.push_back ({ (long) at, l.count }); } }
        else if (b - a >= 4) { std::vector<const std::vector<float>*> tp; for (auto& c : chans) tp.push_back (&c); sp = LostSamples::find (tp, a, b, spec.sensitivity, sr); }
        const auto reach = lostReach (sr);
        const long lim0 = (long) juce::jlimit ((juce::int64) 0, (juce::int64) L, juce::jmax ((juce::int64) s0 + spec.lostLo, (juce::int64) s0 - reach)),
                   lim1 = (long) juce::jlimit ((juce::int64) 0, (juce::int64) L, juce::jmin ((juce::int64) s0 + spec.lostHi, (juce::int64) s1 + reach));
        lostDone = 0;
        for (auto& x : chans) lostDone = juce::jmax (lostDone, LostSamples::mendAll (x, sp, sr, lim0, lim1));
        // a box round a click that turned out to be lost samples: putting them back WAS the repair (the box is clean now; rebuilding it again would only blur the sound)
        if (spec.kind == FixSpec::Kind::Patch && ! sp.empty()) return;
    }
    if (spec.kind == FixSpec::Kind::Patch && spec.repair.mode == RepairMode::Attenuate && spec.repair.linkChannels && chans.size() > 1)
    {
        std::vector<std::vector<float>*> xs; for (auto& c : chans) xs.push_back (&c);
        const long L = (long) chans[0].size(); const long a = juce::jlimit (0L, L, s0), b = juce::jlimit (0L, L, s1);
        if (b - a >= 2) SpectralRepair::attenuate (xs, sr, a, b, spec.f0, spec.f1, spec.repair);
        return;
    }
    for (size_t ci = 0; ci < chans.size(); ++ci)
    {
        auto& x = chans[ci];
        const long L = (long) x.size();
        const long a = juce::jlimit (0L, L, s0), b = juce::jlimit (0L, L, s1);
        if (b - a < 2) continue;
        switch (spec.kind)
        {
            case FixSpec::Kind::Denoise:
                if (spec.dnProfiles != nullptr && ! spec.dnProfiles->empty()) denoiseBox (x, sr, a, b, spec.f0, spec.f1, spec, (*spec.dnProfiles)[juce::jmin (ci, spec.dnProfiles->size() - 1)]);
                break;
            case FixSpec::Kind::Dehum: dehum::remove (x, sr, a, b, spec.hum); break;       // 3.44.0 (its own 50 ms fades at the box's edges; two seconds round the box settle its filters)
            case FixSpec::Kind::Pitch:
            {
                const long ctx = (long) (0.4 * sr);                                    // sound around the part, so the shift is clean right to its edges
                const long c0 = juce::jmax (0L, a - ctx), c1 = juce::jmin (L, b + ctx);
                std::vector<float> seg (x.begin() + c0, x.begin() + c1);
                std::vector<float> shifted;
                if (spec.useCurve)
                {
                    // curve time 0 sits spec.curveZero samples after the start of the fixed part (s0)
                    const double zero = (double) s0 + spec.curveZero - (double) c0;
                    const auto& cv = spec.curve;
                    shifted = PitchShifter::shiftCurve (seg, sr, [&cv, zero, sr] (double i) { return cv.centsAt ((i - zero) / sr); });
                }
                else shifted = PitchShifter::shift (seg, sr, spec.cents);
                const long xf = juce::jmin (xfade, (b - a) / 2);
                for (long n = a; n < b; ++n)
                {
                    double w = 1.0;
                    if (xf > 0) w = juce::jmin (1.0, (double) (n - a) / (double) xf, (double) (b - 1 - n) / (double) xf);
                    // a straight (linear) blend: the two sounds are almost the same, so the two gains must add up to exactly 1
                    x[(size_t) n] = (float) ((1.0 - w) * (double) x[(size_t) n] + w * (double) shifted[(size_t) (n - c0)]);
                }
                break;
            }
            case FixSpec::Kind::Patch: SpectralRepair::repair (x, sr, a, b, spec.f0, spec.f1, spec.repair); break;
            case FixSpec::Kind::Declick: SpectralRepair::declick (x, a, b, spec.sensitivity, nullptr, sr, juce::jmax (0, lostDone)); break;
            case FixSpec::Kind::Reharmonise: break;        // (made by the Re-HarmoniSer window, not here)
            case FixSpec::Kind::Paste: break;              // (above)
        }
    }
}

static juce::int64 marginFor (const FixSpec& spec, double sr, double patchSeconds, double otherSeconds)
{
    return (juce::int64) ((spec.kind == FixSpec::Kind::Patch || spec.kind == FixSpec::Kind::Denoise || spec.kind == FixSpec::Kind::Dehum ? patchSeconds : otherSeconds) * sr);
}


juce::File fixWholeFile (juce::AudioFormatManager& fm, const juce::File& source, juce::int64 s0, juce::int64 s1, const FixSpec& spec,
                         const juce::File& dest, juce::String& error)
{
    return fixWholeFile (fm, source, std::vector<FixOp> { FixOp { spec, s0, s1 } }, dest, error);
}

juce::File fixWholeFile (juce::AudioFormatManager& fm, const juce::File& source, const std::vector<FixOp>& opsIn, const juce::File& dest, juce::String& error)
{
    auto reader = openReader (fm, source);
    if (reader == nullptr) { error = "Cannot read " + source.getFileName(); return {}; }
    const juce::int64 len = reader->lengthInSamples;
    const double sr = reader->sampleRate;
    std::vector<FixOp> ops;
    juce::int64 lo = len, hi = 0, margin = 0;
    for (auto op : opsIn)
    {
        if (op.spec.kind == FixSpec::Kind::Paste)                                  // a pasted consonant keeps its own start (only the part inside the file is added)
        {
            const auto a = juce::jlimit ((juce::int64) 0, len, op.s0), b = juce::jlimit ((juce::int64) 0, len, op.s1);
            if (b <= a) continue;
            lo = juce::jmin (lo, a); hi = juce::jmax (hi, b);
            ops.push_back (op);
            continue;
        }
        op.s0 = juce::jlimit ((juce::int64) 0, len, op.s0); op.s1 = juce::jlimit ((juce::int64) 0, len, op.s1);
        if (op.s1 <= op.s0) continue;
        const auto reach = findsLost (op.spec, sr, op.s0, op.s1) ? lostReach (sr) : 0;            // (the time squeeze that puts lost samples back reaches past the part)
        lo = juce::jmin (lo, juce::jmax ((juce::int64) 0, op.s0 - reach)); hi = juce::jmax (hi, juce::jmin (len, op.s1 + reach)); margin = juce::jmax (margin, marginFor (op.spec, sr, 8.0, 1.0));
        ops.push_back (op);
    }
    if (ops.empty()) { lo = hi = 0; }
    const juce::int64 r0 = juce::jmax ((juce::int64) 0, lo - margin), r1 = juce::jmin (len, hi + margin);
    std::vector<std::vector<float>> seg;
    if (! readRange (*reader, r0, r1 - r0, seg)) { error = "Cannot read " + source.getFileName(); return {}; }
    for (auto& op : ops) applyFix (seg, sr, (long) (op.s0 - r0), (long) (op.s1 - r0), op.spec, (long) (0.02 * sr));

    auto w = makeWavWriter (dest, sr, (int) reader->numChannels);
    if (w == nullptr) { error = "Cannot create " + dest.getFileName(); return {}; }
    const int nc = (int) reader->numChannels;
    DitherOut dout (*w);          // the repaired file is 24 bit: the float result is dithered, not truncated
    std::vector<std::vector<float>> blk;
    constexpr juce::int64 block = 1 << 16;
    for (juce::int64 pos = 0; pos < len; pos += block)
    {
        const auto cnt = juce::jmin (block, len - pos);
        // (3.46.1: a block of the take's file that cannot be read stops the fix with an error - it used to be passed over, and the new file had
        // silence there while the fix was reported as made)
        if (! readRange (*reader, pos, cnt, blk)) { error = "Cannot read " + source.getFileName(); w.reset(); dest.deleteFile(); return {}; }
        for (juce::int64 n = juce::jmax (pos, lo); n < juce::jmin (pos + cnt, hi); ++n)
            for (int c = 0; c < nc; ++c) blk[(size_t) c][(size_t) (n - pos)] = seg[(size_t) c][(size_t) (n - r0)];
        std::vector<const float*> ptrs; for (auto& c : blk) ptrs.push_back (c.data());
        if (! dout.write (ptrs.data(), nc, (int) cnt)) { error = "Disk full or write error."; w.reset(); dest.deleteFile(); return {}; }
    }
    w.reset();
    if (const auto e = checkWrittenLength (&fm, dest, len); e.isNotEmpty()) { error = e; dest.deleteFile(); return {}; }
    return dest;
}

PieceResult fixPiece (juce::AudioFormatManager& fm, const juce::File& source, juce::int64 fileStart, juce::int64 outFrom, juce::int64 outTo,
                      juce::int64 fixFrom, juce::int64 fixTo, const FixSpec& spec, const juce::File& dest, juce::String& error)
{
    return fixPiece (fm, source, fileStart, outFrom, outTo, std::vector<FixOp> { FixOp { spec, fixFrom, fixTo } }, dest, error);
}

PieceResult fixPiece (juce::AudioFormatManager& fm, const juce::File& source, juce::int64 fileStart, juce::int64 outFrom, juce::int64 outTo,
                      const std::vector<FixOp>& opsIn, const juce::File& dest, juce::String& error)
{
    PieceResult res;
    auto reader = openReader (fm, source);
    if (reader == nullptr) { error = "Cannot read " + source.getFileName(); return res; }
    const double sr = reader->sampleRate;
    const juce::int64 fileEnd = fileStart + reader->lengthInSamples;
    const bool startsLater = outFrom < fileStart, endsSooner = outTo > fileEnd;           // (4.2.27: the source has less than was asked for - PieceResult)
    outFrom = juce::jmax (fileStart, outFrom); outTo = juce::jmin (fileEnd, outTo);
    if (outTo - outFrom < 16) { error = "Nothing to process in " + source.getFileName(); return res; }
    std::vector<FixOp> ops; juce::int64 margin = 0;
    for (auto op : opsIn)
    {
        if (op.spec.kind == FixSpec::Kind::Paste)                                  // a pasted consonant keeps its own start (only the part inside the piece is added)
        {
            if (juce::jmin (outTo, op.s1) <= juce::jmax (outFrom, op.s0)) continue;
            ops.push_back (op);
            continue;
        }
        op.s0 = juce::jlimit (outFrom, outTo, op.s0); op.s1 = juce::jlimit (outFrom, outTo, op.s1);
        if (op.s1 <= op.s0) continue;
        margin = juce::jmax (margin, marginFor (op.spec, sr, 8.0, 0.5));
        ops.push_back (op);
    }
    const juce::int64 r0 = juce::jmax (fileStart, outFrom - margin), r1 = juce::jmin (fileEnd, outTo + margin);
    std::vector<std::vector<float>> seg;
    if (! readRange (*reader, r0 - fileStart, r1 - r0, seg)) { error = "Cannot read " + source.getFileName(); return res; }
    for (auto& op : ops) applyFix (seg, sr, (long) (op.s0 - r0), (long) (op.s1 - r0), op.spec, op.spec.kind == FixSpec::Kind::Pitch ? 0 : (long) (0.02 * sr));
    std::vector<std::vector<float>> out;
    for (auto& c : seg) out.emplace_back (c.begin() + (outFrom - r0), c.begin() + (outTo - r0));
    if (! writeWav (dest, out, sr)) { error = "Cannot write " + dest.getFileName(); return res; }
    res.file = dest; res.from = outFrom; res.to = outTo; res.ok = true;
    res.sourceStartsLater = startsLater; res.sourceEndsSooner = endsSooner;
    return res;
}

TakeFixResult fixTakeFiles (juce::AudioFormatManager& fm, const std::vector<juce::File>& sources, const std::vector<juce::File>& dests,
                            juce::int64 s0, juce::int64 s1, const FixSpec& spec, AudioJob* job)
{
    return fixTakeFiles (fm, sources, dests, std::vector<FixOp> { FixOp { spec, s0, s1 } }, job);
}

TakeFixResult fixTakeFiles (juce::AudioFormatManager& fm, const std::vector<juce::File>& sources, const std::vector<juce::File>& dests,
                            const std::vector<FixOp>& ops, AudioJob* job, const std::function<std::shared_ptr<const std::vector<denoise::Profile>> (size_t, const FixSpec&)>& profilesFor,
                            const std::vector<juce::Uuid>& trackOf)
{
    TakeFixResult r;
    // 3.30.0: the files side by side, on as many threads as the machine has to spare (each file's work is its own: its reader, its ops, its new file)
    std::vector<juce::File> made (sources.size());
    std::atomic<int> done { 0 };
    // (3.30.1: no more threads than the memory allows - about 40 bytes a sample a channel for the stretch read and worked on, two channels at most in a take file)
    juce::int64 span = 0; for (auto& o : ops) span = juce::jmax (span, o.s1 - o.s0);
    const int threads = workers::threadsForMemory ((int) sources.size(), 2 * (span + (juce::int64) (16.0 * 96000.0)) * 40);
    const auto began = juce::Time::getHighResolutionTicks();                 // (4.2.18: how long the files took goes to the log)
    r.error = workers::forEach ((int) sources.size(), [&] (int i) -> juce::String
    {
        juce::String err;
        auto mine = ops;
        for (auto& o : mine) if (o.spec.kind == FixSpec::Kind::Denoise) o.spec.dnProfiles = profilesFor ? profilesFor ((size_t) i, o.spec) : nullptr;
        for (auto& o : mine) if (o.spec.kind == FixSpec::Kind::Paste) resolvePaste (o.spec, (size_t) i < trackOf.size() ? trackOf[(size_t) i] : juce::Uuid::null());
        auto f = fixWholeFile (fm, sources[(size_t) i], mine, dests[(size_t) i], err);
        if (f == juce::File()) return err.isNotEmpty() ? err : juce::String ("Could not write " + dests[(size_t) i].getFileName());
        made[(size_t) i] = f;
        if (job != nullptr) job->setProgress ((float) (done.fetch_add (1) + 1) / (float) juce::jmax ((size_t) 1, sources.size()));
        return {};
    }, [job] { return job != nullptr && job->cancelled(); }, threads);
    workers::logTiming ("a take's files written whole (" + juce::String ((int) sources.size()) + (sources.size() == 1 ? " file, " : " files, ") + juce::String ((int) ops.size())
                        + (ops.size() == 1 ? " change)" : " changes)"), threads, workers::secondsSince (began) + (r.error.isNotEmpty() ? "  (" + r.error + ")" : juce::String()));
    for (auto& f : made) if (f != juce::File()) r.newFiles.push_back (f);
    if (r.error.isNotEmpty()) { for (auto& f : r.newFiles) f.deleteFile(); r.newFiles.clear(); }
    // 4.2.34: made - each one as long as its take - but they only count once the window has put them in the take. Cancel pressed while the last
    // of them was being written (the result is then "Cancelled.", and no window deletes anything) left them beside the take's own files.
    else if (job != nullptr) job->addTidy ([files = r.newFiles] { for (auto& f : files) f.deleteFile(); });
    return r;
}
}} // namespace td::audioops

// ======================================================================================================== the room-tone profiles of a file
namespace td { namespace audioops {

DenoiseProfiles learnDenoise (juce::AudioFormatManager& fm, const juce::File& file, juce::int64 s0, juce::int64 s1, const denoise::Params& p, juce::String& error)
{
    return learnDenoise (fm, file, { { s0, s1 } }, p, error);
}
DenoiseProfiles learnDenoise (juce::AudioFormatManager& fm, const juce::File& file, const std::vector<std::pair<juce::int64, juce::int64>>& spans, const denoise::Params& p, juce::String& error)
{
    DenoiseProfiles out;
    auto r = openReader (fm, file);
    if (r == nullptr) { error = "Could not read " + file.getFileName(); return out; }
    std::vector<std::vector<std::vector<float>>> perChannelRegions;              // [channel][span]
    juce::int64 total = 0;
    for (auto sp : spans)
    {
        juce::int64 s0 = juce::jmax<juce::int64> (0, sp.first), s1 = juce::jmin (r->lengthInSamples, sp.second);
        if (s1 <= s0) continue;
        s1 = juce::jmin (s1, s0 + (juce::int64) (60.0 * r->sampleRate));            // (a minute says everything; the marks may well span a movement)
        std::vector<std::vector<float>> ch;
        if (! readRange (*r, s0, s1 - s0, ch)) { error = "Could not read " + file.getFileName(); return out; }
        if (perChannelRegions.size() < ch.size()) perChannelRegions.resize (ch.size());
        for (size_t c = 0; c < ch.size(); ++c) perChannelRegions[c].push_back (std::move (ch[c]));
        total += s1 - s0;
    }
    if (total < (juce::int64) (0.5 * r->sampleRate)) { error = "The marked room tone is too short (mark at least half a second, better two or more)."; return out; }
    out.sampleRate = r->sampleRate; out.channels = (int) r->numChannels;
    for (auto& regions : perChannelRegions) out.perChannel.push_back (denoise::learnProfile (regions, r->sampleRate, p));
    for (auto& pr : out.perChannel) if (! pr.valid()) { error = "The marked room tone is too short for the analysis window."; out = {}; return out; }
    return out;
}

}} // namespace td::audioops
