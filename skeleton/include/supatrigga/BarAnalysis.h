#pragma once
// Pure C++17, no JUCE. v0 analyzer: per-slice energy, gaps (space), crude onsets, phrase edges, beat weight.
// This is a STARTING POINT. See docs/DESIGN.md section 6 for the intended upgrade path
// (spectral-flux onsets, voiced/unvoiced for vocals, transient-snapped slice boundaries).
//
// Real-time rules: analyzeBar() allocates nothing and uses fixed-size arrays. Call it on the audio thread
// (Smart mode: on the lookahead buffer; Live mode: on the previous bar).
#include "Pattern.h"
#include "Timing.h"
#include <algorithm>
#include <cmath>

namespace supatrigga
{
struct SliceFeatures
{
    float energyDb = -120.0f; // RMS of the slice (both channels), dBFS
    float onset = 0.0f;       // 0..1, how strongly this slice starts with a rise in energy (v0: energy delta)
    float beatWeight = 0.0f;  // 0..1, rhythmic strength of the slice's start position (1 = downbeat)
    bool gap = false;         // slice is "space": below the gap threshold
    bool phraseStart = false; // first non-gap slice after a gap (or bar start)
    bool phraseEnd = false;   // non-gap slice followed by a gap
};

struct BarAnalysis
{
    int numSlices = 8;
    std::array<SliceFeatures, kMaxSlices> slice{};
};

struct AnalyzerSettings
{
    Material material = Material::FullMix; // TODO: material-specific rules (see DESIGN.md)
    float gapThresholdDb = -45.0f;         // TODO: adaptive threshold relative to the bar's own level
    float sensitivity = 0.5f;              // TODO: scales onset/gap detection
};

inline float beatWeightForSlice(int i, int numSlices, TimeSig ts)
{
    if (i == 0)
        return 1.0f;
    const double startQ = i * quarterNotesPerBar(ts) / numSlices;
    const double frac = startQ - std::floor(startQ);
    if (frac < 1e-6)
        return 0.7f; // on a beat
    if (std::fabs(frac - 0.5) < 1e-6)
        return 0.5f; // on an off-beat eighth
    return 0.25f;    // 16ths and finer
}

// l, r: the whole bar (numSamples long). numSlices: power of two, 1..kMaxSlices.
inline BarAnalysis analyzeBar(const float* l, const float* r, int numSamples, int numSlices, TimeSig ts,
                              const AnalyzerSettings& s)
{
    BarAnalysis a;
    a.numSlices = std::clamp(numSlices, 1, kMaxSlices);
    if (numSamples <= 0)
        return a;

    float prevDb = -120.0f;
    for (int i = 0; i < a.numSlices; ++i)
    {
        const int begin = static_cast<int>((static_cast<int64_t>(numSamples) * i) / a.numSlices);
        const int end = static_cast<int>((static_cast<int64_t>(numSamples) * (i + 1)) / a.numSlices);
        double sum = 0.0;
        for (int n = begin; n < end; ++n)
            sum += 0.5 * (static_cast<double>(l[n]) * l[n] + static_cast<double>(r[n]) * r[n]);
        const double ms = end > begin ? sum / (end - begin) : 0.0;

        SliceFeatures& f = a.slice[i];
        f.energyDb = ms > 1e-12 ? static_cast<float>(10.0 * std::log10(ms)) : -120.0f;
        f.gap = f.energyDb < s.gapThresholdDb;
        f.onset = f.gap ? 0.0f : std::clamp((f.energyDb - prevDb) / 20.0f, 0.0f, 1.0f); // v0: rise in dB / 20
        f.beatWeight = beatWeightForSlice(i, a.numSlices, ts);
        prevDb = f.energyDb;
    }
    for (int i = 0; i < a.numSlices; ++i)
    {
        SliceFeatures& f = a.slice[i];
        if (f.gap)
            continue;
        f.phraseStart = (i == 0) || a.slice[i - 1].gap;
        f.phraseEnd = (i + 1 < a.numSlices) && a.slice[i + 1].gap;
    }
    return a;
}
} // namespace supatrigga
