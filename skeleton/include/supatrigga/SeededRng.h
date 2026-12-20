#pragma once
// Pure C++17, no JUCE. Deterministic, per-instance, platform-independent randomness.
// Replaces global std::rand() (clock-seeded, shared across instances/threads) in the original.
// Rule: the Director's output for a given (seed, barIndex, analysis, params) must be identical every time,
// so bounces match playback and scrubbing/looping is repeatable.
#include <cstdint>

namespace supatrigga
{
inline uint64_t splitmix64(uint64_t x)
{
    x += 0x9E3779B97F4A7C15ull;
    x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ull;
    x = (x ^ (x >> 27)) * 0x94D049BB133111EBull;
    return x ^ (x >> 31);
}

inline uint64_t mixSeed(uint64_t seed, int64_t barIndex)
{
    return splitmix64(seed ^ splitmix64(static_cast<uint64_t>(barIndex)));
}

// PCG32. Small, fast, no allocation: safe on the audio thread.
class Rng
{
public:
    explicit Rng(uint64_t seed)
    {
        state = splitmix64(seed);
        inc = splitmix64(seed ^ 0xDA3E39CB94B95BDBull) | 1ull;
        nextU32();
    }

    uint32_t nextU32()
    {
        const uint64_t old = state;
        state = old * 6364136223846793005ull + inc;
        const uint32_t xorshifted = static_cast<uint32_t>(((old >> 18u) ^ old) >> 27u);
        const uint32_t rot = static_cast<uint32_t>(old >> 59u);
        return (xorshifted >> rot) | (xorshifted << ((0u - rot) & 31u));
    }

    float nextFloat() { return static_cast<float>(nextU32() >> 8) * (1.0f / 16777216.0f); } // [0,1)
    bool chance(float p) { return nextFloat() < p; }
    int range(int n) { return n <= 0 ? 0 : static_cast<int>(nextU32() % static_cast<uint32_t>(n)); } // [0,n); modulo bias negligible here

private:
    uint64_t state = 0;
    uint64_t inc = 1;
};
} // namespace supatrigga
