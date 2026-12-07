// fermata 4.2.9: the "already used" overlay of the take window - its parts that need no window (src/ui/VersionSearch.h):
//   - pieces of a take that follow on from each other are one stretch; pieces of different takes, or apart, are not
//   - a take's parts made ready to draw: joined, the possible ones cut back to where no sure part is
//   - the search itself on made-up music (a tune of 150 notes, as takes: the whole of it, the same played 3 % slower after two seconds of
//     nothing, its second half only, and another tune): the first 30 s of the first take are found in the slower one, to within a few tenths
//     of a second at both ends; not in the half that does not have them, nor in the other tune; and not on top of themselves in their own take
//   - with bars: the same result searching only round the stretch's bars
#include "../src/ui/VersionSearch.h"
#include <cstdio>
#include <random>
using namespace td;
static int fails = 0, checks = 0;
#define CHECK(x) do { ++checks; if (! (x)) { ++fails; std::printf ("  FAIL line %d: %s\n", __LINE__, #x); } } while (0)

namespace
{
const double kRate = 22050.0, kTwoPi = 6.283185307179586;
/** A tune: 'notes' notes of 'noteSeconds' each, their pitches a random walk from 'seed'; 'stretch' plays it slower (> 1) or faster. */
std::vector<float> tune (int seed, int notes, double noteSeconds, double stretch = 1.0, double silenceBefore = 0.0, int firstNote = 0)
{
    std::mt19937 rng ((unsigned) seed);
    std::uniform_int_distribution<int> step (-4, 4);
    std::vector<int> midi; int m = 64;
    for (int i = 0; i < notes; ++i) { m = juce::jlimit (48, 84, m + step (rng)); midi.push_back (m); }
    const double len = noteSeconds * stretch;
    std::vector<float> x ((size_t) ((silenceBefore + (notes - firstNote) * len) * kRate), 0.0f);
    for (int i = firstNote; i < notes; ++i)
    {
        const double f = 440.0 * std::pow (2.0, (midi[(size_t) i] - 69) / 12.0);
        const auto a = (size_t) ((silenceBefore + (i - firstNote) * len) * kRate), n = (size_t) (len * kRate);
        for (size_t k = 0; k < n && a + k < x.size(); ++k)
        {
            const double t = (double) k / kRate, env = std::min (1.0, t / 0.02) * std::min (1.0, (len - t) / 0.05);
            double v = 0.0; for (int h = 1; h <= 4; ++h) v += std::sin (kTwoPi * f * h * t) / h;
            x[a + k] += (float) (0.2 * env * v);
        }
    }
    return x;
}
takematch::Fingerprint fingerprintOf (const std::vector<float>& x) { return takematch::analyseSamples (x.data(), (juce::int64) x.size(), kRate); }
}

int main()
{
    std::printf ("-- pieces that follow on are one stretch\n");
    {
        const juce::Uuid a, b;
        auto m = usedparts::mergePieces ({ { a, 10.0, 20.0 }, { b, 3.0, 4.0 }, { a, 20.0, 31.5 }, { a, 40.0, 41.0 }, { a, 0.0, 5.0 }, { a, 4.0, 6.0 }, { juce::Uuid::null(), 1.0, 2.0 }, { b, 9.0, 9.0 } });
        CHECK (m.size() == 4);
        int na = 0, nb = 0; bool joined = false, apart = false, overlap = false;
        for (auto& p : m)
        {
            if (p.take == a) { ++na; joined = joined || (p.in == 10.0 && p.out == 31.5); apart = apart || (p.in == 40.0 && p.out == 41.0); overlap = overlap || (p.in == 0.0 && p.out == 6.0); }
            if (p.take == b) { ++nb; CHECK (p.in == 3.0 && p.out == 4.0); }
        }
        CHECK (na == 3 && nb == 1 && joined && apart && overlap);
    }
    std::printf ("-- a take's parts made ready to draw\n");
    {
        std::vector<usedparts::Part> p { { 10.0, 20.0, false }, { 19.9, 30.0, false }, { 30.1, 31.0, false }, { 50.0, 60.0, false },      // three that join, one apart
                                         { 25.0, 35.0, true },                                                                             // possible: only 31 - 35 is left of it
                                         { 52.0, 58.0, true },                                                                             // possible, inside a sure one: nothing left
                                         { 70.0, 80.0, true }, { 79.5, 81.0, true },                                                       // two possibles that join
                                         { 48.0, 62.0, true },                                                                             // possible round a sure one: both sides left
                                         { 5.0, 5.0, false } };                                                                            // empty
        usedparts::tidy (p);
        CHECK (p.size() == 6);
        if (p.size() == 6)
        {
            CHECK (! p[0].possible && p[0].start == 10.0 && p[0].end == 31.0);
            CHECK (p[1].possible && p[1].start == 31.0 && p[1].end == 35.0);
            CHECK (p[2].possible && p[2].start == 48.0 && p[2].end == 50.0);
            CHECK (! p[3].possible && p[3].start == 50.0 && p[3].end == 60.0);
            CHECK (p[4].possible && p[4].start == 60.0 && p[4].end == 62.0);
            CHECK (p[5].possible && p[5].start == 70.0 && p[5].end == 81.0);
        }
        std::vector<usedparts::Part> none; usedparts::tidy (none); CHECK (none.empty());
    }
    std::printf ("-- the search on made-up music\n");
    {
        const double note = 0.4; const int notes = 150;                  // 60 s
        const auto whole = fingerprintOf (tune (7, notes, note));
        const auto slower = fingerprintOf (tune (7, notes, note, 1.03, 2.0));
        const auto secondHalf = fingerprintOf (tune (7, notes, note, 1.0, 1.0, 75));
        const auto other = fingerprintOf (tune (99, notes, note));
        CHECK (! whole.empty() && ! slower.empty() && ! secondHalf.empty() && ! other.empty());
        const double in = 0.0, out = 30.0;                               // the stretch in the edit: the first 30 s of the first take
        const auto cut = takeversions::passageOf (whole, in, out);
        CHECK (! cut.part.empty() && std::abs (cut.part.lengthSeconds() - 30.0) < 0.2);

        const auto t0 = juce::Time::getMillisecondCounterHiRes();
        const auto inSlower = takeversions::searchTake (cut, slower, true, 0, 0, 0, 0, false, in, out);
        const double ms = juce::Time::getMillisecondCounterHiRes() - t0;
        CHECK (inSlower.sure.size() == 1);
        if (inSlower.sure.size() == 1)
        {
            const double wantStart = 2.0, wantEnd = 2.0 + 30.0 * 1.03;
            std::printf ("   in the slower take: found %.2f - %.2f s, wanted %.2f - %.2f s (the search took %.0f ms)\n", inSlower.sure[0].start, inSlower.sure[0].end, wantStart, wantEnd, ms);
            CHECK (std::abs (inSlower.sure[0].start - wantStart) < 0.5);
            CHECK (std::abs (inSlower.sure[0].end - wantEnd) < 0.5);
        }
        const auto inHalf = takeversions::searchTake (cut, secondHalf, true, 0, 0, 0, 0, false, in, out);
        CHECK (inHalf.sure.empty());
        const auto inOther = takeversions::searchTake (cut, other, true, 0, 0, 0, 0, false, in, out);
        CHECK (inOther.sure.empty());
        const auto inOwn = takeversions::searchTake (cut, whole, true, 0, 0, 0, 0, true, in, out);       // its own take: the stretch itself is not "another place"
        CHECK (inOwn.sure.empty());
        const auto asOther = takeversions::searchTake (cut, whole, true, 0, 0, 0, 0, false, in, out);    // (the same fingerprint as another take: found where it is)
        CHECK (asOther.sure.size() == 1 && std::abs (asOther.sure[0].start - in) < 0.3 && std::abs (asOther.sure[0].end - out) < 0.3);

        std::printf ("-- with bars: only round the stretch's bars\n");
        // every take has bars 1 - 150 (a note a bar); the stretch is bars 1 - 75
        const auto map = takematch::barMapOf (whole, 1, 150, whole.lengthSeconds());
        CHECK (map.valid());
        const int barLo = map.barAt (in), barHi = map.barAt (out - 0.01);
        std::printf ("   the stretch is bars %d - %d\n", barLo, barHi);
        CHECK (barLo >= 1 && barLo <= 3 && barHi >= 72 && barHi <= 78);
        const auto barred = takeversions::searchTake (cut, slower, false, barLo, barHi, 1, 150, false, in, out);
        CHECK (barred.sure.size() == 1);
        if (barred.sure.size() == 1 && inSlower.sure.size() == 1)
        {
            CHECK (std::abs (barred.sure[0].start - inSlower.sure[0].start) < 0.3);
            CHECK (std::abs (barred.sure[0].end - inSlower.sure[0].end) < 0.3);
        }
        // a later stretch (30 - 45 s), found in the take that only has the second half: 75 notes in, so 30 s is its 1 s
        const auto later = takeversions::passageOf (whole, 30.0, 45.0);
        const auto inHalf2 = takeversions::searchTake (later, secondHalf, true, 0, 0, 0, 0, false, 30.0, 45.0);
        CHECK (inHalf2.sure.size() == 1);
        if (inHalf2.sure.size() == 1)
        {
            std::printf ("   a later stretch in the half take: found %.2f - %.2f s, wanted 1.00 - 16.00 s\n", inHalf2.sure[0].start, inHalf2.sure[0].end);
            CHECK (std::abs (inHalf2.sure[0].start - 1.0) < 0.5 && std::abs (inHalf2.sure[0].end - 16.0) < 0.5);
        }
    }
    if (fails == 0) std::printf ("USED PARTS TESTS PASSED (%d checks)\n", checks);
    else std::printf ("USED PARTS TESTS: %d FAILED of %d\n", fails, checks);
    return fails == 0 ? 0 : 1;
}
