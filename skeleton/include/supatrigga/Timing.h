#pragma once
// Pure C++17, no JUCE. Fixes the bar-length / bar-position problems in the original processBlock.
//
// Original problems this replaces:
//  1. Bar length in PPQ used the NUMERATOR as quarter notes (wrong unless the denominator is 4).
//  2. If the host gave no last-bar-start, the code treated the current position as a bar start,
//     which resets positionInMeasure at the start of EVERY block.
//  3. Position was only recomputed when play/stop toggled, so loop jumps and relocations
//     drifted until the next bar boundary landed inside a block.
// Call computeBarTiming() once per block, from the host's PPQ, and trust the result.
#include <cmath>
#include <cstdint>
#include <optional>

namespace supatrigga
{
struct TimeSig
{
    int numerator = 4;
    int denominator = 4;
};

inline double quarterNotesPerBar(TimeSig ts)
{
    return ts.numerator * 4.0 / ts.denominator;
}

struct BarTiming
{
    double samplesPerBar = 0.0;
    double positionInBar = 0.0;    // samples since bar start, in [0, samplesPerBar)
    double samplesToNextBar = 0.0; // from the start of this block
    int64_t barIndex = 0;          // absolute bar number (assumes constant meter; see TODO)
};

// ppq: host PPQ position at the START of the block.
// lastBarStartPpq: host-provided bar start, if available (may be wrong or missing in some hosts).
// TODO: hosts with meter changes mid-project need the host's bar index instead of ppq / qpb.
inline std::optional<BarTiming> computeBarTiming(double ppq, double bpm, TimeSig ts, double sampleRate,
                                                 std::optional<double> lastBarStartPpq = std::nullopt)
{
    if (bpm < 20.0 || ts.numerator <= 0 || ts.denominator <= 0 || sampleRate <= 0.0)
        return std::nullopt;

    const double qpb = quarterNotesPerBar(ts);
    const double samplesPerQuarter = sampleRate * 60.0 / bpm;

    double barStart;
    if (lastBarStartPpq && *lastBarStartPpq <= ppq + 1e-9 && (ppq - *lastBarStartPpq) < qpb - 1e-9)
        barStart = *lastBarStartPpq; // host value is plausible: use it
    else
        barStart = std::floor(ppq / qpb + 1e-9) * qpb; // otherwise assume bars start at ppq 0

    double posQ = ppq - barStart;
    if (posQ < 0.0 || posQ >= qpb)
        posQ = 0.0;

    BarTiming t;
    t.samplesPerBar = qpb * samplesPerQuarter;
    t.positionInBar = posQ * samplesPerQuarter;
    t.samplesToNextBar = t.samplesPerBar - t.positionInBar;
    t.barIndex = static_cast<int64_t>(std::floor(barStart / qpb + 0.5));
    return t;
}
} // namespace supatrigga
