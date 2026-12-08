// fermata 4.2.9: the "already used" overlay of the take window - its parts that need no window (src/ui/VersionSearch.h):
//   - pieces of a take that follow on from each other are one stretch; pieces of different takes, or apart, are not
//   - a take's parts made ready to draw: joined, the possible ones cut back to where no sure part is
//   - the search itself on made-up music (a tune of 150 notes, as takes: the whole of it, the same played 3 % slower after two seconds of
//     nothing, its second half only, and another tune): the first 30 s of the first take are found in the slower one, to within a few tenths
//     of a second at both ends; not in the half that does not have them, nor in the other tune; and not on top of themselves in their own take
//   - with bars: the same result searching only round the stretch's bars
// fermata 4.2.12: a take that has all the stretch's bars is searched with leeway - slower than the usual limits allow, played differently,
//   its bars not where they should be; the likeliest place as "possible"; nothing in other music; the stretch's own take as ever
#include "../src/ui/VersionSearch.h"
#include <cstdio>
#include <random>
using namespace td;
static int fails = 0, checks = 0;
#define CHECK(x) do { ++checks; if (! (x)) { ++fails; std::printf ("  FAIL line %d: %s\n", __LINE__, #x); } } while (0)

namespace
{
const double kRate = 22050.0, kTwoPi = 6.283185307179586;
/** A tune: 'notes' notes of 'noteSeconds' each, their pitches a random walk from 'seed'; 'stretch' plays it slower (> 1) or faster;
    'wrongEvery': every so many notes is another note (4.2.12: the same music played differently). */
std::vector<float> tune (int seed, int notes, double noteSeconds, double stretch = 1.0, double silenceBefore = 0.0, int firstNote = 0, int wrongEvery = 0)
{
    std::mt19937 rng ((unsigned) seed);
    std::uniform_int_distribution<int> step (-4, 4);
    std::vector<int> midi; int m = 64;
    for (int i = 0; i < notes; ++i) { m = juce::jlimit (48, 84, m + step (rng)); midi.push_back (m); }
    if (wrongEvery > 0) for (int i = wrongEvery / 2; i < notes; i += wrongEvery) midi[(size_t) i] += (i % 2 == 0 ? 5 : -6);      // (played differently: every so many notes another note)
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
    std::printf ("-- 4.2.12: a take that has all the stretch's bars is searched with leeway\n");
    {
        using How = takeversions::Found::How;
        const double note = 0.4; const int notes = 150;                  // 60 s; every take has bars 1 - 150 (a note a bar)
        const auto whole = fingerprintOf (tune (7, notes, note));
        const double in = 20.0, out = 29.0;                              // the stretch in the edit: 9 s of the first take
        const auto cut = takeversions::passageOf (whole, in, out);
        const auto map = takematch::barMapOf (whole, 1, 150, whole.lengthSeconds());
        const int barLo = map.barAt (in), barHi = map.barAt (out - 0.01);
        auto search = [&] (const takematch::Fingerprint& take, bool leeway) { return takeversions::searchTake (cut, take, false, barLo, barHi, 1, 150, false, in, out, leeway, true); };
        auto say = [] (const char* what, const takeversions::Found& f)
        {
            std::printf ("   %s: %d sure, %d possible; the likeliest place differs by %.3f at %.1f s, tempo x%.2f\n", what, (int) f.sure.size(), (int) f.maybe.size(), f.nearestCost, f.nearestAt, f.nearestStretch);
        };
        // played as ever (3 % slower): found by the usual limits - the leeway changes nothing
        {
            const auto take = fingerprintOf (tune (7, notes, note, 1.03, 2.0));
            const auto usual = search (take, false), with = search (take, true);
            CHECK (usual.sure.size() == 1 && with.sure.size() == 1 && usual.how == How::asEver && with.how == How::asEver);
            if (usual.sure.size() == 1 && with.sure.size() == 1) CHECK (usual.sure[0].start == with.sure[0].start && usual.sure[0].end == with.sure[0].end);
        }
        // 30 % slower, a note in twelve another: too slow for the usual limits (0.8 - 1.25) - nothing; with the bars' leeway it is found, where it is
        {
            const auto take = fingerprintOf (tune (7, notes, note, 1.3, 2.0, 0, 12));
            const auto usual = search (take, false), with = search (take, true);
            say ("30 % slower, usual limits", usual); say ("30 % slower, with leeway", with);
            CHECK (usual.sure.empty() && usual.maybe.empty() && usual.how == How::nothing && usual.nearestCost > takematch::kVersionCost);
            CHECK (with.sure.size() == 1 && with.how == How::withLeeway && with.nearestCost <= takeversions::kBarsCost && with.nearestStretch > 1.25);
            if (with.sure.size() == 1)
            {
                std::printf ("   found %.2f - %.2f s, wanted %.2f - %.2f s\n", with.sure[0].start, with.sure[0].end, 2.0 + in * 1.3, 2.0 + out * 1.3);
                CHECK (std::abs (with.sure[0].start - (2.0 + in * 1.3)) < 0.7 && std::abs (with.sure[0].end - (2.0 + out * 1.3)) < 0.9);
            }
        }
        // the same tempo, a note in five another: over the usual limit (0.15), within the bars' (0.20)
        {
            const auto take = fingerprintOf (tune (7, notes, note, 1.0, 2.0, 0, 5));
            const auto usual = search (take, false), with = search (take, true);
            say ("a note in five another, with leeway", with);
            CHECK (usual.sure.empty() && usual.how == How::nothing && usual.nearestCost > takematch::kVersionCost && usual.nearestCost <= takeversions::kBarsCost);
            CHECK (with.sure.size() == 1 && with.how == How::withLeeway);
            if (with.sure.size() == 1) CHECK (std::abs (with.sure[0].start - (2.0 + in)) < 0.7 && std::abs (with.sure[0].end - (2.0 + out)) < 0.9);
        }
        // a note in three another: over the bars' limit too - the likeliest place is shown, as possible
        {
            const auto take = fingerprintOf (tune (7, notes, note, 1.0, 2.0, 0, 3));
            const auto usual = search (take, false), with = search (take, true);
            say ("a note in three another, with leeway", with);
            CHECK (usual.sure.empty() && usual.maybe.empty());
            CHECK (with.sure.empty() && with.maybe.size() == 1 && with.how == How::nearest && with.nearestCost > takeversions::kBarsCost && with.nearestCost <= takeversions::kBarsNearestCost);
            if (with.maybe.size() == 1) CHECK (std::abs (with.maybe[0].start - (2.0 + in)) < 1.0 && std::abs (with.maybe[0].end - (2.0 + out)) < 1.2);
        }
        // every other note another, and another tune altogether: nothing, leeway or not
        {
            const auto half = search (fingerprintOf (tune (7, notes, note, 1.0, 2.0, 0, 2)), true);
            const auto other = search (fingerprintOf (tune (99, notes, note)), true);
            say ("every other note another", half); say ("another tune", other);
            CHECK (half.sure.empty() && half.maybe.empty() && half.how == How::nothing && half.nearestCost > takeversions::kBarsNearestCost);
            CHECK (other.sure.empty() && other.maybe.empty() && other.how == How::nothing);
        }
        // forty seconds of another tune before it: its bars are not where they should be. With leeway the whole take is searched too (usual limits)
        {
            auto x = tune (99, 100, note); const auto y = tune (7, notes, note);
            x.insert (x.end(), y.begin(), y.end());
            const auto take = fingerprintOf (x);
            const auto usual = search (take, false), with = search (take, true);
            say ("after 40 s of another tune, with leeway", with);
            CHECK (usual.sure.empty() && usual.maybe.empty());
            CHECK (with.sure.size() == 1 && with.how == How::elsewhere && with.to < 40.0 + in);
            if (with.sure.size() == 1) CHECK (std::abs (with.sure[0].start - (40.0 + in)) < 0.5 && std::abs (with.sure[0].end - (40.0 + out)) < 0.5);
        }
        // the stretch's own take is searched as ever, whatever is asked
        {
            const auto own = takeversions::searchTake (cut, whole, false, barLo, barHi, 1, 150, true, in, out, true, false);
            CHECK (own.sure.empty() && own.maybe.empty());
        }
        // the search itself with a tempo range of its own (core/TakeMatch.h): 30 % slower is outside the usual one and inside 0.7 - 1.45
        {
            const auto take = fingerprintOf (tune (7, notes, note, 1.3, 2.0));
            for (auto& v : takematch::findVersions (cut.passage, take)) CHECK (v.stretch <= 1.25);       // (whatever the usual range finds there is not the whole of it)
            const auto wide = takematch::findVersions (cut.passage, take, takematch::kVersionCost, 0, -1, takeversions::kBarsMinStretch, takeversions::kBarsMaxStretch);
            CHECK (! wide.empty() && wide[0].stretch > 1.25 && wide[0].stretch < 1.35);
        }
    }
    if (fails == 0) std::printf ("USED PARTS TESTS PASSED (%d checks)\n", checks);
    else std::printf ("USED PARTS TESTS: %d FAILED of %d\n", fails, checks);
    return fails == 0 ? 0 : 1;
}
