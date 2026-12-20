// Plain-assert tests, no framework. Build: see ../CMakeLists.txt or AGENTS.md.
#include "supatrigga/BarAnalysis.h"
#include "supatrigga/Director.h"
#include "supatrigga/Timing.h"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <vector>

using namespace supatrigga;

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { std::printf("FAIL line %d: %s\n", __LINE__, #cond); ++failures; } } while (0)
static bool near(double a, double b, double eps = 1e-6) { return std::fabs(a - b) < eps; }

static void testTiming()
{
    // 4/4 @120bpm @48k: 2 beats/sec -> 4 quarters = 2s = 96000 samples
    auto t = computeBarTiming(5.0, 120.0, {4, 4}, 48000.0);
    CHECK(t && near(t->samplesPerBar, 96000.0) && near(t->positionInBar, 24000.0) && t->barIndex == 1);

    // 6/8 = 3 quarter notes per bar (the original code used 6 here)
    t = computeBarTiming(3.0, 120.0, {6, 8}, 48000.0);
    CHECK(t && near(t->samplesPerBar, 72000.0) && near(t->positionInBar, 0.0) && t->barIndex == 1);

    // 7/8 = 3.5 quarter notes
    t = computeBarTiming(0.0, 120.0, {7, 8}, 48000.0);
    CHECK(t && near(t->samplesPerBar, 84000.0));

    // Host-provided bar start agrees with the fallback
    auto a = computeBarTiming(5.0, 120.0, {4, 4}, 48000.0, 4.0);
    auto b = computeBarTiming(5.0, 120.0, {4, 4}, 48000.0, std::nullopt);
    CHECK(a && b && near(a->positionInBar, b->positionInBar));

    // A plausible host bar start is trusted; an implausible one (here: in the future) is rejected and the
    // position is derived from PPQ instead. The original code reset position every block in this situation.
    auto c = computeBarTiming(5.5, 120.0, {4, 4}, 48000.0, 5.5);
    auto d = computeBarTiming(5.5, 120.0, {4, 4}, 48000.0, 99.0);
    CHECK(c && near(c->positionInBar, 0.0));
    CHECK(d && near(d->positionInBar, 36000.0)); // 1.5 quarters * 24000 samples/quarter
    CHECK(!computeBarTiming(1.0, 10.0, {4, 4}, 48000.0)); // tempo too low
    CHECK(near(t->samplesToNextBar, t->samplesPerBar - t->positionInBar));
}

static void testRng()
{
    Rng a(123), b(123), c(124);
    bool same = true, diff = false;
    for (int i = 0; i < 100; ++i)
    {
        const uint32_t x = a.nextU32(), y = b.nextU32(), z = c.nextU32();
        same = same && (x == y);
        diff = diff || (x != z);
    }
    CHECK(same);
    CHECK(diff);
    Rng r(7);
    for (int i = 0; i < 1000; ++i)
    {
        const float f = r.nextFloat();
        CHECK(f >= 0.0f && f < 1.0f);
        const int k = r.range(5);
        CHECK(k >= 0 && k < 5);
    }
}

static std::vector<float> makeBar(int samples, int numSlices, int gapFrom, int gapTo)
{
    std::vector<float> x(samples);
    for (int n = 0; n < samples; ++n)
    {
        const int slice = static_cast<int>((static_cast<long long>(n) * numSlices) / samples);
        const bool gap = slice >= gapFrom && slice < gapTo;
        x[n] = gap ? 0.0f : 0.5f * std::sin(2.0f * 3.14159265f * 220.0f * n / 48000.0f);
    }
    return x;
}

static void testAnalysis()
{
    const int N = 96000, S = 16;
    auto bar = makeBar(N, S, 8, 12);
    auto a = analyzeBar(bar.data(), bar.data(), N, S, {4, 4}, {});
    CHECK(a.numSlices == S);
    for (int i = 0; i < S; ++i)
        CHECK(a.slice[i].gap == (i >= 8 && i < 12));
    CHECK(a.slice[7].phraseEnd);
    CHECK(a.slice[12].phraseStart);
    CHECK(near(a.slice[0].beatWeight, 1.0));
    CHECK(near(a.slice[4].beatWeight, 0.7)); // beat 2 of 4/4 at 16 slices
    CHECK(near(a.slice[2].beatWeight, 0.5)); // off-beat eighth
}

static void testDirector()
{
    const int N = 96000, S = 16;
    auto bar = makeBar(N, S, 8, 12);
    auto a = analyzeBar(bar.data(), bar.data(), N, S, {4, 4}, {});

    DirectorParams p;
    p.intensity = 0.8f; p.space = 0.25f; p.arcBars = 4; p.arcAmount = 0.5f;

    for (int64_t bi = 0; bi < 200; ++bi)
    {
        const int barInArc = static_cast<int>(bi % p.arcBars);
        BarPattern pat = generateBar(a, p, 42, bi, barInArc);
        int affected = 0;
        for (int i = 0; i < S; ++i)
        {
            if (isAffected(pat.slice[i])) ++affected;
            CHECK(pat.slice[i].lookBack >= 0 && pat.slice[i].lookBack <= i); // look-back only
        }
        CHECK(!isAffected(pat.slice[0]));                    // opening slice protected
        for (int i = 8; i < 12; ++i)
            CHECK(!isAffected(pat.slice[i]));                // nothing glitched inside the gap
        const float share = p.intensity * (1.0f - p.space) * arcGain(barInArc, p.arcBars, p.arcAmount);
        CHECK(affected <= static_cast<int>(std::lround(share * S)));
        // determinism
        BarPattern again = generateBar(a, p, 42, bi, barInArc);
        for (int i = 0; i < S; ++i)
            CHECK(again.slice[i].lookBack == pat.slice[i].lookBack && again.slice[i].reverse == pat.slice[i].reverse
                  && again.slice[i].brake == pat.slice[i].brake && again.slice[i].silent == pat.slice[i].silent);
    }

    // Different bars give different patterns (not stuck)
    BarPattern p0 = generateBar(a, p, 42, 0, 3), p1 = generateBar(a, p, 42, 1, 3);
    bool differs = false;
    for (int i = 0; i < S; ++i)
        differs = differs || p0.slice[i].lookBack != p1.slice[i].lookBack || p0.slice[i].reverse != p1.slice[i].reverse
                  || p0.slice[i].brake != p1.slice[i].brake || p0.slice[i].silent != p1.slice[i].silent;
    CHECK(differs);

    // Locks survive
    BarPattern locks;
    locks.numSlices = S;
    locks.slice[5].locked = true;
    locks.slice[5].reverse = true;
    BarPattern pat = generateBar(a, p, 42, 3, 3, &locks);
    CHECK(pat.slice[5].locked && pat.slice[5].reverse);

    // Arc builds toward the end
    CHECK(arcGain(0, 4, 0.5f) < arcGain(3, 4, 0.5f));
    CHECK(near(arcGain(3, 4, 0.5f), 1.0));
}

int main()
{
    testTiming();
    testRng();
    testAnalysis();
    testDirector();
    if (failures == 0)
        std::printf("ALL TESTS PASSED\n");
    return failures == 0 ? 0 : 1;
}
