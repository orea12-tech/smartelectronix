# AGENTS.md: SupaTrigga successor

You are helping build an improved version of SupaTrigga (a tempo-locked beat-slicing glitch plugin by Bram de Jong). **Read `docs/DESIGN.md` first**; it is the source of truth for goals, findings and phases.

## Project in one paragraph

Keep SupaTrigga's slice-and-rearrange engine, but make its randomness *musical*: weighted by what the audio is doing (phrases, gaps, onsets, beat position), bounded by an effect budget, shaped by a tension arc, and deterministic per bar via a seed. Then add slice editing, better sound (real crossfades, tape-stop curves, ratchets) and MIDI/sidechain integration, only where it serves that goal.

## Repo and build

- Upstream repo: https://github.com/bdejong/smartelectronix (plugin source in `supatrigga/`), JUCE 8 + CMake 3.22+, GPL-3.0. Work on a fork/branch.
- Build all: `cmake -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build --config Release`
- Build one plugin: `cd supatrigga && cmake -B build && cmake --build build`
- Artefacts: `build/<pluginname>/<PluginName>_artefacts/` (Standalone, AU, VST3). JUCE is fetched by CMake.
- Core tests (no JUCE needed): `g++ -std=c++17 -Wall -Wextra -I skeleton/include skeleton/tests/test_core.cpp -o test_core && ./test_core` (or `cmake -S skeleton -B skeleton/build && cmake --build skeleton/build && ctest --test-dir skeleton/build`). Expect `ALL TESTS PASSED`.

## Where things go

- Copy `skeleton/include/supatrigga/*.h` into the plugin (e.g. `supatrigga/Source/core/`) and include them from `PluginProcessor.cpp`; do not fork the logic. Keep the core free of JUCE so it stays unit-testable.
- `reference/` has read-only snapshots of the original sources for orientation. The live files in the repo win if they differ.

## Rules

1. **Real-time safety in `processBlock`:** no allocation, locks, I/O, `std::rand`, exceptions. Preallocate in `prepareToPlay`.
2. **Determinism:** pattern generation must depend only on (seed, barIndex, analysis, params). No clock or global RNG.
3. **Do not change parameter IDs** casually; session compatibility matters. If you change a parameter's type or range, bump its `ParameterID` version and say so.
4. **Verify before assuming:** `PluginProcessor.h` and `Theme.h` were not available when the design was written. Read them before relying on `MAXSIZE`, `MAXSLIDES`, `BITSLIDES`, `FADETIME`. `kMaxSlices`/`kBitSlides` in `Pattern.h` must match them.
5. **Keep UI additions few.** Macro controls (Smartness, Intensity, Space, Variety, Arc) plus the pattern view; no feature creep.
6. **Licensing:** GPL-3.0 upstream. Don't add dependencies with incompatible licenses.
7. Add or extend tests with every change to the core; run them before finishing.

## Work order (details and acceptance criteria in `docs/DESIGN.md` section 10)

1. Foundation: swap position logic for `computeBarTiming`; seeded RNG + Seed param + save pattern in state; dry/wet; mono; Slices choice param; crossfades; presets.
2. Analyzer integration (onsets, adaptive gaps, Material switch, Smart mode with reported latency).
3. Director integration (`generateBar`, Smartness/Intensity/Space/Variety/Arc).
4. Editor: pattern view, locks/overrides, seed/re-roll/capture/undo.
5. Sound extras.
6. MIDI, sidechain, optional multiband.

Start with step 1, and before coding, list which of the "Known issues" (DESIGN.md section 4) you can reproduce.

## Definition of done for any task

Builds on macOS/Windows/Linux (or states which was tested); core tests pass; no new warnings; behaviour verified in a host or offline harness; summary of what changed and what is still unverified.
