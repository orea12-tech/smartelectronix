#pragma once
// Pure C++17, no JUCE. Shared data types between Analyzer, Director, Engine and Editor.
#include <array>
#include <cstdint>

namespace supatrigga
{
// VERIFY: must match MAXSLIDES / BITSLIDES in supatrigga/Source/PluginProcessor.h.
// That header was NOT available when this skeleton was written (rate-limited page).
constexpr int kMaxSlices = 128;
constexpr int kBitSlides = 7; // log2(kMaxSlices)

enum class Material { Drums, Vocal, Melodic, FullMix };
enum class Mode { Live, Smart }; // Live = zero latency; Smart = look ahead one bar (reports latency)

// What happens in one slice of the bar.
struct SliceEvent
{
    int lookBack = 0;      // slices (of the CURRENT grid) to read back from; 0 = play in place.
                           // Smart mode may later allow negative values (forward jumps).
    bool reverse = false;  // NOTE: the original engine only reverses DISPLACED slices
                           // (reverse && offset > 0). The new engine should allow in-place reverse.
    bool brake = false;    // tape-stop style slowdown (original: "stop" / "Slow")
    bool silent = false;
    int ratchets = 1;      // 1 = none; 2, 3, 4 = repeats inside the slice (TODO: Director does not set yet)
    bool locked = false;   // user lock: the Director must not overwrite this slice
};

inline bool isAffected(const SliceEvent& e)
{
    return e.lookBack != 0 || e.reverse || e.brake || e.silent || e.ratchets > 1;
}

struct BarPattern
{
    int numSlices = 8; // current grid: power of two, 1..kMaxSlices
    uint64_t seed = 0;
    std::array<SliceEvent, kMaxSlices> slice{};
};
} // namespace supatrigga
