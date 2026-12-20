#pragma once
// Pure C++17, no JUCE. The "musical director": turns analysis + params into a BarPattern.
// Randomness stays, but is weighted by what the audio is doing, bounded by a budget, and seeded per bar.
// See docs/DESIGN.md section 6 for the full intent. This v0 is a readable reference, not the final word.
#include "BarAnalysis.h"
#include "Pattern.h"
#include "SeededRng.h"
#include <algorithm>
#include <cmath>

namespace supatrigga
{
struct DirectorParams
{
    float smartness = 1.0f; // 0 = original-style chaos (TODO: port original randomize()); 1 = fully musical
    // Original knobs, now meaning "relative share of each effect type among affected slices":
    float rearrange = 0.9f, repeat = 0.4f, reverse = 0.15f, brake = 0.05f, silence = 0.0f;
    // New musical controls:
    float intensity = 0.6f; // max share of slices that may be affected, before space and arc
    float space = 0.3f;     // share of the bar kept clean (reduces the budget)
    float variety = 0.4f;   // 0 = one dominant effect per bar, 1 = freely mixed
    int arcBars = 4;        // length of the tension arc (1 = off)
    float arcAmount = 0.5f; // 0 = flat intensity, 1 = builds from near-nothing to full over the arc
};

enum class Effect { Rearrange, Repeat, Reverse, Brake, Silence };

// Intensity multiplier for bar `barInArc` (0-based) of an arc `arcBars` long. Last bar of the arc = 1.0.
inline float arcGain(int barInArc, int arcBars, float arcAmount)
{
    if (arcBars <= 1)
        return 1.0f;
    const float t = static_cast<float>(std::clamp(barInArc, 0, arcBars - 1)) / static_cast<float>(arcBars - 1);
    return (1.0f - arcAmount) + arcAmount * t;
}

namespace detail
{
inline Effect pickEffect(Rng& rng, const DirectorParams& p)
{
    const float w[5] = {p.rearrange, p.repeat, p.reverse, p.brake, p.silence};
    float total = 0.0f;
    for (float x : w)
        total += std::max(x, 0.0f);
    if (total <= 1e-6f)
        return Effect::Rearrange;
    float r = rng.nextFloat() * total;
    for (int i = 0; i < 5; ++i)
    {
        r -= std::max(w[i], 0.0f);
        if (r < 0.0f)
            return static_cast<Effect>(i);
    }
    return Effect::Rearrange;
}

// Applies one effect to slice i. Look-back only (matches the zero-latency engine): sources are slices j < i.
inline void applyEffect(BarPattern& out, const BarAnalysis& a, int i, Effect e, Rng& rng)
{
    SliceEvent& ev = out.slice[i];
    switch (e)
    {
        case Effect::Rearrange:
        {
            // Prefer an earlier, non-gap slice of similar loudness, so the swap doesn't punch a hole or jump level.
            float total = 0.0f;
            float w[kMaxSlices] = {};
            for (int j = 0; j < i; ++j)
            {
                if (a.slice[j].gap)
                    continue;
                w[j] = 1.0f / (3.0f + std::fabs(a.slice[j].energyDb - a.slice[i].energyDb));
                total += w[j];
            }
            if (total <= 0.0f)
                return;
            float r = rng.nextFloat() * total;
            for (int j = 0; j < i; ++j)
            {
                r -= w[j];
                if (r < 0.0f && w[j] > 0.0f)
                {
                    ev.lookBack = i - j;
                    return;
                }
            }
            return;
        }
        case Effect::Repeat:
            if (i >= 1 && !a.slice[i - 1].gap)
                ev.lookBack = 1; // stutter: replay the previous slice
            return;
        case Effect::Reverse: ev.reverse = true; return; // in-place reverse (engine must support)
        case Effect::Brake: ev.brake = true; return;
        case Effect::Silence: ev.silent = true; return;
    }
}
} // namespace detail

// locks: optional existing pattern whose slices with locked == true are preserved untouched.
// barInArc: 0-based bar number within the tension arc (caller: barIndex mod arcBars).
inline BarPattern generateBar(const BarAnalysis& a, const DirectorParams& p, uint64_t seed, int64_t barIndex,
                              int barInArc, const BarPattern* locks = nullptr)
{
    BarPattern out;
    out.numSlices = a.numSlices;
    out.seed = seed;
    Rng rng(mixSeed(seed, barIndex));
    const int n = a.numSlices;

    // 1. Preserve user locks.
    bool locked[kMaxSlices] = {};
    if (locks != nullptr)
        for (int i = 0; i < n; ++i)
            if (locks->slice[i].locked)
            {
                out.slice[i] = locks->slice[i];
                locked[i] = true;
            }

    // 2. Musical weight per slice. smartness blends flat odds (classic) with content-aware odds.
    float w[kMaxSlices] = {};
    float totalW = 0.0f;
    int eligible = 0;
    for (int i = 0; i < n; ++i)
    {
        if (locked[i])
            continue;
        const SliceFeatures& f = a.slice[i];
        float musical = 0.2f + 0.5f * f.onset + (f.phraseEnd ? 0.6f : 0.0f);
        musical *= (1.0f - 0.8f * f.beatWeight); // keep strong beats clean
        float wi = (1.0f - p.smartness) * 1.0f + p.smartness * musical;
        if (p.smartness > 0.25f && (f.gap || i == 0)) // never glitch space; leave the bar's opening alone
            wi = 0.0f;
        w[i] = std::max(wi, 0.0f);
        if (w[i] > 0.0f)
        {
            totalW += w[i];
            ++eligible;
        }
    }

    // 3. Budget: how many slices may be affected this bar.
    const float share = std::clamp(p.intensity * (1.0f - p.space) * arcGain(barInArc, p.arcBars, p.arcAmount), 0.0f, 1.0f);
    const int budget = std::min(static_cast<int>(std::lround(share * n)), eligible);

    // 4. Dominant effect for the bar, then pick slices by weight without replacement.
    const Effect dominant = detail::pickEffect(rng, p);
    for (int k = 0; k < budget && totalW > 1e-9f; ++k)
    {
        float r = rng.nextFloat() * totalW;
        int pick = -1;
        for (int i = 0; i < n; ++i)
        {
            if (w[i] <= 0.0f)
                continue;
            r -= w[i];
            if (r < 0.0f)
            {
                pick = i;
                break;
            }
        }
        if (pick < 0)
            break;
        totalW -= w[pick];
        w[pick] = 0.0f;

        const Effect e = rng.chance(p.variety) ? detail::pickEffect(rng, p) : dominant;
        detail::applyEffect(out, a, pick, e, rng);
    }
    return out;
}
} // namespace supatrigga
