// fermata 4.0.0: the tempo map (src/core/TempoMap.h) and its click (MapClick, src/core/PitchPipe.h).
//   - a line of bars at one tempo: every beat where it should be; two lines with different bars
//   - a tempo change: even to the ear (the same ratio from each beat to the next) and it ARRIVES at the end tempo on the first beat after the line
//   - a drawn curve is followed, keeps its ends when the tempos are typed anew, and is made smooth without moving its ends
//   - from a bar to a bar, with a count-in; the file, there and back; a damaged file is put right
//   - the click: each beat sounds at its sample (blocks of every size), the first of the bar accented, quavers between, it stops itself at the
//     end, stop() lets the last click ring out and starts no more, and a second start takes over
#include "../src/core/TempoMap.h"
#include <cstdio>
using namespace td;
static int fails = 0, checks = 0;
#define CHECK(x) do { ++checks; if (! (x)) { ++fails; std::printf ("  FAIL line %d: %s\n", __LINE__, #x); } } while (0)

/** Renders 'samples' of the click in blocks of 'block' and returns the samples where a sound starts after silence (onsets). */
static std::vector<juce::int64> onsets (MapClick& mc, juce::int64 samples, int block, std::vector<float>* peaks = nullptr)
{
    std::vector<float> buf ((size_t) block), all;
    for (juce::int64 p = 0; p < samples; p += block)
    {
        const int n = (int) juce::jmin ((juce::int64) block, samples - p);
        if (mc.render (buf.data(), n)) all.insert (all.end(), buf.begin(), buf.begin() + n); else all.insert (all.end(), (size_t) n, 0.0f);
    }
    std::vector<juce::int64> on; juce::int64 quietFor = 1000000;
    for (size_t i = 0; i < all.size(); ++i)
    {
        if (std::abs (all[i]) > 1.0e-6f)
        {
            if (quietFor > 200) { on.push_back ((juce::int64) i); if (peaks != nullptr) { float pk = 0.0f; for (size_t k = i; k < juce::jmin (all.size(), i + 2400); ++k) pk = juce::jmax (pk, std::abs (all[k])); peaks->push_back (pk); } }
            quietFor = 0;
        }
        else ++quietFor;
    }
    return on;
}

int main()
{
    // ---- steady lines
    {
        TempoMapDef m; m.sections.clear();
        TempoSection a; a.bars = 20; a.beatsPerBar = 4; a.bpm = 120.0; m.sections.push_back (a);
        TempoSection b; b.bars = 60; b.beatsPerBar = 5; b.bpm = 120.0; m.sections.push_back (b);
        CHECK (m.totalBars() == 80 && m.firstBarOf (1) == 21 && m.sectionOfBar (20) == 0 && m.sectionOfBar (21) == 1 && m.sectionOfBar (81) == -1);
        double total = 0.0; const auto beats = m.beats (1, 0, 0, &total);
        CHECK (beats.size() == 20 * 4 + 60 * 5 && std::abs (total - 190.0) < 1e-9);
        CHECK (std::abs (beats[80].seconds - 40.0) < 1e-9 && beats[80].bar == 21 && beats[80].beat == 0 && beats[80].perBar == 5 && beats[84].beat == 4 && beats[85].bar == 22);
        CHECK (std::abs (m.seconds (21, 22) - 5.0) < 1e-9);
        // from a bar to a bar, after the map's count-in: one bar to begin with, in that bar's tempo and bar length
        CHECK (m.countIn.amount == 1 && ! m.countIn.inBeats && ! m.countIn.own);
        auto one = m.beats (21, 22, true, &total);
        CHECK (one.size() == 15 && one[0].countIn && one[0].bar == 0 && one[0].beat == 0 && one[4].beat == 4 && ! one[5].countIn && one[5].bar == 21 && std::abs (one[5].seconds - 2.5) < 1e-9 && std::abs (total - 7.5) < 1e-9);
        m.countIn.amount = 2;
        const auto part = m.beats (21, 22, true, &total);
        CHECK (part.size() == 20 && part[0].countIn && part[0].bar == -1 && part[5].bar == 0 && part[9].countIn && ! part[10].countIn && part[10].bar == 21 && std::abs (part[10].seconds - 5.0) < 1e-9 && std::abs (total - 10.0) < 1e-9);
        CHECK (m.beats (21, 22, false).size() == 10 && ! m.beats (21, 22, false).front().countIn);            // (not asked for: straight in)
        // counted in beats: it ends where a bar would (3 beats before a 5/4 bar are its 3rd, 4th and 5th)
        m.countIn.inBeats = true; m.countIn.amount = 3;
        const auto pick = m.beats (21, 21, true, &total);
        CHECK (pick.size() == 8 && pick[0].countIn && pick[0].beat == 2 && pick[0].bar == 0 && pick[2].beat == 4 && ! pick[3].countIn && pick[3].beat == 0 && std::abs (total - 4.0) < 1e-9);
        m.countIn.amount = 7;                                                                                  // (more than a bar: the bar before is -1)
        const auto seven = m.beats (21, 21, true);
        CHECK (seven.size() == 12 && seven[0].bar == -1 && seven[0].beat == 3 && seven[1].beat == 4 && seven[2].bar == 0 && seven[2].beat == 0 && seven[6].beat == 4);
        // its own tempo and time signature: 2 bars of 3/8 at 90, then the map at its own tempo
        m.countIn.inBeats = false; m.countIn.amount = 2; m.countIn.own = true; m.countIn.beatsPerBar = 3; m.countIn.beatUnit = 8; m.countIn.bpm = 90.0;
        const auto own = m.beats (1, 1, true, &total);
        CHECK (own.size() == 10 && own[0].perBar == 3 && own[0].unit == 8 && std::abs (own[0].bpm - 90.0) < 1e-9 && own[5].countIn && ! own[6].countIn && own[6].perBar == 4 && std::abs (own[6].bpm - 120.0) < 1e-9
               && std::abs (own[6].seconds - 4.0) < 1e-9 && std::abs (total - 6.0) < 1e-9);
        m.countIn.amount = 0; CHECK (m.beats (1, 1, true).size() == 4);                                        // none
        m.countIn = TempoCountIn(); m.countIn.amount = 900; m.countIn.bpm = 1e9; m.tidy(); CHECK (m.countIn.amount == TempoCountIn::kMaxBars && m.countIn.bpm == 400.0);
        m.countIn.inBeats = true; m.countIn.amount = 900; m.tidy(); CHECK (m.countIn.amount == TempoCountIn::kMaxBeats);
        CHECK (m.beats (500, 0, 0).front().bar == 80 && m.beats (10, 3, 0).size() == 4);            // out of range: the last bar; an end before the start: that one bar
    }
    // ---- a tempo change: even, and it arrives
    {
        TempoMapDef m; m.sections.clear();
        TempoSection a; a.bars = 4; a.beatsPerBar = 4; a.bpm = 120.0; a.endBpm = 60.0; m.sections.push_back (a);
        TempoSection b; b.bars = 2; b.beatsPerBar = 4; b.bpm = 60.0; m.sections.push_back (b);
        const auto beats = m.beats (1, 0, 0);
        CHECK (beats.size() == 24 && std::abs (beats[0].bpm - 120.0) < 1e-9 && std::abs (beats[16].bpm - 60.0) < 1e-9);
        bool even = true; const double ratio = beats[1].bpm / beats[0].bpm;
        for (int i = 1; i < 16; ++i) if (std::abs (beats[(size_t) i].bpm / beats[(size_t) i - 1].bpm - ratio) > 1e-12) even = false;
        CHECK (even && ratio < 1.0 && std::abs (beats[15].bpm * ratio - 60.0) < 1e-9);               // the same step into the next line as between any two beats
        CHECK (std::abs (a.tempoAt (0.5) - std::sqrt (120.0 * 60.0)) < 1e-9);                        // half way: the geometric middle (84.85), not 90
        for (size_t i = 0; i + 1 < beats.size(); ++i) CHECK (std::abs (beats[i + 1].seconds - beats[i].seconds - 60.0 / beats[i].bpm) < 1e-12);
        // getting faster works the same way
        TempoSection c = a; c.bpm = 60.0; c.endBpm = 120.0;
        CHECK (std::abs (c.tempoAt (0.5) - std::sqrt (7200.0)) < 1e-9 && c.changes() && ! b.changes() && b.endTempo() == 60.0);
    }
    // ---- a drawn curve
    {
        TempoSection s; s.bars = 8; s.bpm = 100.0; s.endBpm = 50.0; s.custom = true; s.makeCurve();
        CHECK (s.curve.size() == (size_t) TempoSection::kCurvePoints && std::abs (s.curve.front() - 100.0) < 1e-9 && std::abs (s.curve.back() - 50.0) < 1e-9);
        TempoSection even = s; even.custom = false;
        CHECK (std::abs (s.tempoAt (0.37) - even.tempoAt (0.37)) < 0.02);                             // straight from the even change: the same to a fiftieth of a beat a minute
        // drawn: slow at first, then quickly (held at 100 for three quarters, with a wobble), then down
        for (size_t i = 0; i < s.curve.size(); ++i) { const double x = (double) i / 64.0; s.curve[i] = x < 0.75 ? 100.0 + (i % 2 == 0 ? 3.0 : -3.0) : 100.0 - 50.0 * (x - 0.75) / 0.25; }
        s.curve.front() = 100.0;
        CHECK (s.drawn() && std::abs (s.tempoAt (0.875) - 75.0) < 1e-9);
        double rough = 0.0, smooth = 0.0;
        for (size_t i = 2; i < 40; ++i) rough += std::abs (s.curve[i] - 2.0 * s.curve[i - 1] + s.curve[i - 2]);
        s.smoothCurve();
        for (size_t i = 2; i < 40; ++i) smooth += std::abs (s.curve[i] - 2.0 * s.curve[i - 1] + s.curve[i - 2]);
        CHECK (smooth < 0.02 * rough && std::abs (s.curve.front() - 100.0) < 1e-9 && std::abs (s.curve.back() - 50.0) < 1e-9 && s.tempoAt (0.3) > 95.0 && s.tempoAt (0.95) < 70.0);
        // the tempos typed anew: the shape stays, the ends move
        const double mid = s.tempoAt (0.5);
        s.bpm = 110.0; s.endBpm = 60.0; s.pinCurve();
        CHECK (std::abs (s.curve.front() - 110.0) < 1e-9 && std::abs (s.curve.back() - 60.0) < 1e-9 && std::abs (s.tempoAt (0.5) - (mid + 10.0)) < 1e-6);
        // in a map: the beats follow it
        TempoMapDef m; m.sections = { s };
        const auto beats = m.beats (1, 0, 0);
        CHECK (beats.size() == 32 && std::abs (beats[16].bpm - s.tempoAt (0.5)) < 1e-9);
    }
    // ---- the file
    {
        TempoMapDef m; m.name = "Scherzo"; m.sections.clear();
        TempoSection a; a.bars = 12; a.beatsPerBar = 6; a.beatUnit = 8; a.bpm = 132.5; m.sections.push_back (a);
        TempoSection b; b.bars = 3; b.beatsPerBar = 3; b.bpm = 132.5; b.endBpm = 88.0; b.custom = true; b.makeCurve(); b.curve[10] += 4.0; m.sections.push_back (b);
        m.countIn.amount = 6; m.countIn.inBeats = true; m.countIn.own = true; m.countIn.beatsPerBar = 3; m.countIn.beatUnit = 8; m.countIn.bpm = 96.5;
        const auto f = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("fermata_tempo_test").getChildFile ("Scherzo.fmtempo");
        juce::String err; CHECK (m.save (f, &err) && f.existsAsFile());
        TempoMapDef r; CHECK (TempoMapDef::load (f, r));
        CHECK (r.countIn.amount == 6 && r.countIn.inBeats && r.countIn.own && r.countIn.beatsPerBar == 3 && r.countIn.beatUnit == 8 && std::abs (r.countIn.bpm - 96.5) < 1e-12);      // (the map's own count-in travels with it)
        CHECK (r.name == "Scherzo" && r.sections.size() == 2 && r.sections[0].beatUnit == 8 && r.sections[0].bars == 12 && std::abs (r.sections[0].bpm - 132.5) < 1e-12 && r.sections[0].endBpm == 0.0);
        CHECK (r.sections[1].custom && r.sections[1].curve.size() == b.curve.size() && std::abs (r.sections[1].curve[10] - b.curve[10]) < 1e-9 && std::abs (r.seconds() - m.seconds()) < 1e-9);
        // not a tempo map; and one with values out of range
        f.replaceWithText ("{\"format\":\"Fermata project\"}"); CHECK (! TempoMapDef::load (f, r));
        f.replaceWithText ("not json"); CHECK (! TempoMapDef::load (f, r));
        f.replaceWithText ("{\"format\":\"Fermata tempo map\",\"sections\":[{\"bars\":-4,\"beats\":900,\"unit\":7,\"bpm\":1e9,\"endBpm\":-3,\"custom\":true},7,{\"bars\":2,\"beats\":4,\"unit\":4,\"bpm\":\"x\"}]}");
        CHECK (TempoMapDef::load (f, r) && r.sections.size() == 2 && r.sections[0].bars == 1 && r.sections[0].beatsPerBar == 32 && r.sections[0].beatUnit == 4 && r.sections[0].bpm == 400.0 && ! r.sections[0].custom && r.sections[1].bpm == 20.0);
        f.replaceWithText ("{\"format\":\"Fermata tempo map\",\"sections\":[]}"); CHECK (TempoMapDef::load (f, r) && r.sections.size() == 1);
        CHECK (r.countIn.amount == 1 && ! r.countIn.inBeats && ! r.countIn.own);                              // (a file with no count-in in it: one bar, as a new map has)
        f.replaceWithText ("{\"format\":\"Fermata tempo map\",\"sections\":[],\"countIn\":{\"amount\":-5,\"inBeats\":true,\"own\":true,\"beats\":0,\"unit\":5,\"bpm\":\"x\"}}");
        CHECK (TempoMapDef::load (f, r) && r.countIn.amount == 0 && r.countIn.beatsPerBar == 1 && r.countIn.beatUnit == 4 && r.countIn.bpm == 20.0);
        f.getParentDirectory().deleteRecursively();
        // the take window's settings, there and back
        TempoClickDef d; CHECK (d.isDefault());
        d.mapFile = "Scherzo.fmtempo"; d.startBar = 5; d.endBar = 9; d.sound = 4; d.levelDb = -9.5f; d.quaverTicks = true; d.outputs = { 2, 3, 7 }; d.toTalkback = true; d.accent = false;
        const auto e = TempoClickDef::fromVar (juce::JSON::parse (juce::JSON::toString (d.toVar())));
        CHECK (! d.isDefault() && e.mapFile == d.mapFile && e.startBar == 5 && e.endBar == 9 && e.sound == 4 && e.levelDb == -9.5f && e.quaverTicks && e.outputs == d.outputs && e.toTalkback && ! e.accent);
        CHECK (TempoClickDef::fromVar (juce::var()).isDefault() && TempoClickDef::fromVar (juce::JSON::parse ("{\"map\":\"..\\\\..\\\\x.fmtempo\"}")).mapFile.containsChar ('\\') == false);
    }
    // ---- the click
    {
        const double sr = 48000.0;
        TempoMapDef m; m.sections.clear();
        TempoSection a; a.bars = 2; a.beatsPerBar = 3; a.bpm = 150.0; a.endBpm = 75.0; m.sections.push_back (a);
        double secs = 0.0; const auto beats = m.beats (1, 0, 1, &secs);
        juce::int64 total = 0;
        auto list = std::make_shared<const std::vector<MapClickEvent>> (TempoMapDef::events (beats, sr, &total));
        CHECK (beats.size() == 9 && list->size() == 18 && total == (juce::int64) std::llround (secs * sr));       // (a quarter-note beat: one quaver between each two)
        for (int block : { 64, 257, 480, 4096 })
        {
            MapClick mc; mc.prepare (sr); mc.setSound (ClickTrack::Click); mc.setLevelDb (0.0f); mc.setAccent (true);
            float one[8]; CHECK (! mc.render (one, 8) && ! mc.running());
            mc.start (list, total); CHECK (mc.running());
            std::vector<float> peaks;
            const auto on = onsets (mc, total + 48000, block, &peaks);
            CHECK (on.size() == beats.size());
            bool exact = on.size() == beats.size();
            for (size_t i = 0; exact && i < on.size(); ++i) if (std::abs (on[i] - (juce::int64) std::llround (beats[i].seconds * sr)) > 1) exact = false;
            CHECK (exact);                                                                              // each beat to the sample, whatever the block
            CHECK (! mc.running() && mc.beatCount() == 9 && mc.barNow() == 2 && mc.beatNow() == 2 && mc.perBarNow() == 3);
            if (peaks.size() == 9) CHECK (peaks[0] > peaks[1] * 1.2f && peaks[3] > peaks[4] * 1.2f && std::abs (peaks[1] - peaks[2]) < 1e-4f);   // the first of each bar accented
            CHECK (! mc.render (one, 8));                                                               // and silent after
        }
        // quavers on: a tick between the beats too
        {
            MapClick mc; mc.prepare (sr); mc.setSound (ClickTrack::Click); mc.setLevelDb (0.0f); mc.setQuaverTicks (true); mc.setTickDb (-6.0f);
            mc.start (list, total);
            CHECK (onsets (mc, total + 48000, 512).size() == 18);
        }
        // stop: no more clicks start; a new start takes over from its beginning; a null list stops
        {
            MapClick mc; mc.prepare (sr); mc.setSound (ClickTrack::Click); mc.setLevelDb (0.0f);
            mc.start (list, total);
            const juce::int64 firstTwo = (juce::int64) std::llround (beats[2].seconds * sr) - 100;
            CHECK (onsets (mc, firstTwo, 256).size() == 2);
            mc.stop(); CHECK (! mc.running());
            CHECK (onsets (mc, 96000, 256).size() <= 1);                                               // (at most the tail of the click that was sounding)
            mc.start (list, total);
            mc.start (list, total);                                                                     // (twice before the audio thread looks: the first is let go of here)
            CHECK (onsets (mc, total + 48000, 300).size() == 9 && ! mc.running());
            mc.start (nullptr, 0); CHECK (! mc.running());
            // a new sample rate while it plays: it stops (the list was made for the old rate)
            mc.start (list, total); float b[64]; mc.render (b, 64); mc.prepare (44100.0); CHECK (! mc.running() && ! mc.render (b, 64));
        }
        // the engine's sounds together: the map's click reaches only its own outputs
        {
            AuxSounds aux; aux.prepare (sr, 512);
            aux.mapClick.setLevelDb (0.0f); aux.setMapClickOutputs ({ 1, 3 }); aux.setClickOutputs ({ 0 });
            aux.mapClick.start (list, total);
            std::vector<float> c0 (512, 0.0f), c1 (512, 0.0f), c2 (512, 0.0f), c3 (512, 0.0f); float* out[4] = { c0.data(), c1.data(), c2.data(), c3.data() };
            aux.process (out, 4, 512);
            auto peak = [] (const std::vector<float>& v) { float p = 0.0f; for (float x : v) p = juce::jmax (p, std::abs (x)); return p; };
            CHECK (peak (c1) > 0.1f && peak (c3) == peak (c1) && peak (c0) == 0.0f && peak (c2) == 0.0f);
            CHECK (aux.talkbackMix (512) == nullptr);
            aux.setMapClickToTalkback (true); aux.setTalkbackLevels (1.0f, 0.5f);
            aux.render (512); CHECK (aux.talkbackMix (512) != nullptr);
        }
    }
    std::printf (fails == 0 ? "TEMPO MAP TESTS PASSED (%d checks)\n" : "%d of %d checks FAILED\n", fails == 0 ? checks : fails, checks);
    return fails == 0 ? 0 : 1;
}
