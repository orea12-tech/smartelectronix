# SupaTrigga successor: design brief

Status: design agreed in conversation with the project owner; code skeleton in `skeleton/` compiles and passes its own tests (pure C++17, no JUCE). Nothing here has been built against JUCE or run in a DAW.

## 1. Goal

Build on Bram de Jong's SupaTrigga (a tempo-locked beat-slicing stutter/glitch effect) and make it better than the original ever was, first for the owner's own use, possibly for release.

The owner's experience with the original: put it on an instrument or audio file and trust it. It always stayed in time and gave good effects here and there, but it was not musical. It did not know where to leave space or how much of one effect to do at once. On vocals it should be smart enough to notice phrases and words where an effect actually adds something.

Design principle: **keep the randomness, but make it musical.** Random choices stay random, but are weighted by what the audio is doing, bounded by a budget, and seeded so they are repeatable. Everything else on the roadmap is applied only where it serves that goal. Do not bloat the UI.

## 2. Source of truth

- Upstream: https://github.com/bdejong/smartelectronix (plugin in `supatrigga/`). Per its README it has been converted to JUCE 8 + CMake (with help from Claude Code), builds AU/VST3/Standalone on macOS, Windows and Linux, and is GPL-3.0 with a dual-license option (commercial licensing and a CLA via Bram).
- `reference/` holds snapshots (taken from `master` at design time) of `PluginProcessor.cpp`, `SupaTriggaEditor.cpp` (only the first ~200 of 350 lines were read) and `SupaTriggaEditor.h`.
- **Not seen:** `PluginProcessor.h` and `Theme.h` (they were saved as GitHub rate-limit pages). So these are UNVERIFIED: values of `MAXSIZE`, `MAXSLIDES`, `BITSLIDES`, `FADETIME`; parameter ID strings; the Theme constants. Read them first; `skeleton/include/supatrigga/Pattern.h` assumes `kMaxSlices = 128`, `kBitSlides = 7`.
- Licensing: GPL-3.0 release is fine. A closed-source or paid version needs Bram's commercial license. Not legal advice.

## 3. How the original engine works (from `reference/PluginProcessor.cpp`)

- `processBlock` needs host transport: playing, BPM, time signature, PPQ. If any is missing it passes audio through unchanged (so Standalone likely does nothing).
- It records each sample into `leftBuffer/rightBuffer` at `positionInMeasure` and outputs from the same buffer at an earlier index. Output is always from the past, so there is zero latency, and a rearranged slice can only replay earlier audio from the same bar. The first slice is never displaced.
- `sequencer[MAXSLIDES]` holds per-slice `offset` (look-back, in 1/MAXSLIDES-of-bar units), `reverse`, `stop` (tape-stop style slowdown), `silence`. It is re-rolled once per bar by `randomize()` using global `std::rand()`.
- Slice grid: the "Slices" parameter is a float 0..1 mapped to a power of two, `1 << int(value * (BITSLIDES + 0.5))`. Grid changes are deferred to bar/slice boundaries.
- Boundary handling is a gain dip: it looks `FADETIME` samples ahead and, if the source or direction changes, fades gain toward zero (one-pole), then back up. It is a dip, not a crossfade.
- "Slow" uses an exponential speed ramp with Hermite interpolation (`hermiteInverse`).
- Parameters and defaults: Slices 0.3, Slow Speed 0.25, Reverse Prob 0.15, Slow Prob 0.05, Rearrange Prob 0.95, Silence Prob 0.0, Repeat Prob 0.4, plus bool toggles Instant Reverse / Instant Slow / Instant Repeat.
- State: only the APVTS parameters are saved. The generated pattern is not.

## 4. Known issues (from reading the code; not confirmed by running it)

Line numbers refer to `reference/PluginProcessor.cpp`.

1. **Non-deterministic randomness.** `randomize()` (l.459) uses global `std::rand()` seeded from the clock (constructor). Bounces differ from playback, loops differ every pass, `std::rand` state is shared across instances and threads. Pattern is not saved.
2. **Wrong bar length for non-/4 meters.** `samplesInMeasure` (l.254) correctly uses the denominator, but `beatsPerBar = numerator` (l.262) is then used as PPQ (quarter notes). In 6/8 the bar is 3 quarters, not 6.
3. **Per-block position reset when the host gives no last-bar-start.** `barStartPos` falls back to `ppqPos` (l.249), distance to next bar becomes 0, and `positionInMeasure` resets at sample 0 of every block.
4. **Position only resyncs on play/stop** (`playbackChanged`, l.258/281). Loop jumps and relocations while playing drift until a bar boundary falls inside a block. Position should be derived from PPQ every block.
5. **Stereo only** (`isBusesLayoutSupported`, l.172). No mono. No dry/wet mix. One program, no presets.
6. **Fade is a dip to silence** (l.341-357), not a crossfade, so every jump has a small gap. `FADETIME` is a fixed sample count (verify): fade length changes with sample rate.
7. **Reverse only applies to displaced slices** (`reverse && offset > 0`, in `randomize()` and the playback branch). In-place reverse is impossible.
8. **Possible silent buffer limit:** writes are skipped when `positionInMeasure >= MAXSIZE`. Check whether a bar at slow tempo can exceed `MAXSIZE`.
9. **Slices is a continuous float** quantised internally; should be a choice parameter for clean automation and display.
10. **Effects are applied with no regard to content** (silence, phrase starts, beat 1 can all be glitched). This is the main product problem; see section 6.

Some of these may already behave differently in real hosts. Treat the list as a test plan, not as established fact.

## 5. Target architecture

```
Host transport (PPQ, BPM, time sig)
        |
     Timing  ---- computeBarTiming(): position from PPQ every block, correct for any meter
        |
   Bar buffer (record) ----> Analyzer ----> BarAnalysis (per-slice features)
                                                  |
 UI (locks, seed, reroll)  --->  Director  --> BarPattern (per-slice events)
                                                  |
                                       Engine (playback: read heads, crossfades, brake, reverse)
                                                  |
                                              Output (+ dry/wet mix)
```

- `skeleton/include/supatrigga/` contains `Pattern.h`, `Timing.h`, `SeededRng.h`, `BarAnalysis.h`, `Director.h`. All are pure C++17, allocation-free, audio-thread safe, and unit-tested without JUCE. The JUCE plugin should include them, not copy them.
- Thread model: audio thread owns the analyzer, director and engine. The editor reads a snapshot of the current `BarPattern`/`BarAnalysis` through a lock-free handoff (e.g. a triple buffer or a seqlock copy) and sends lock/override edits back the same way. No allocation, locks or `std::rand` on the audio thread.

### Modes

- **Live (zero latency):** analyze the bar as it is recorded plus the previous bar(s); decide the next bar's pattern from history. Look-back only, like the original.
- **Smart (lookahead):** delay the output by one bar (report latency to the host so PDC compensates), analyze the whole bar before playing it, and allow forward jumps (`lookBack < 0`) and full permutations. Default for loops and recorded material. Not suitable for live monitoring. Report latency correctly and update it when tempo or meter changes.

## 6. The musical layer

### 6.1 Analyzer (what to listen for)

v0 in `BarAnalysis.h`: per-slice RMS energy, gap (space) flag, crude onset strength (energy rise), phrase start/end, beat weight. Intended upgrades, in order:

1. Spectral-flux onset detection (FFT ~1024, hop ~256), used both as a feature and to snap slice boundaries to real hits (hybrid grid/transient slicing).
2. Adaptive gap threshold relative to the bar's own level, with hysteresis and a minimum gap length, so room tone and reverb tails don't break phrase detection.
3. Vocal handling: phrases = regions between gaps longer than a minimum; word-ish segments from onsets plus energy dips; voiced/unvoiced (zero-crossing rate + spectral tilt, or a light pitch tracker) so effects favor phrase tails, last words and stressed syllables and leave first words alone. Word-level segmentation without ML is approximate: works on clean vocals, degrades on dense mixes, heavy reverb and backing vocals. Hence a user-set **Material** switch (Drums / Vocal / Melodic / Full mix), sensitivity control, and manual override rather than relying on auto-detect.
4. Optional later: a small VAD/ML model, only if it stays real-time safe and light.

### 6.2 Director (how to decide)

Implemented as a readable reference in `Director.h` (`generateBar`). Rules:

- **Weighted odds.** Per-slice weight = a base + onset strength + phrase-end bonus, scaled down on strong beats. Gap slices and the opening slice get zero weight when `smartness > 0.25`. `smartness` blends flat (classic) and content-aware weights.
- **Effect budget.** At most `intensity * (1 - space) * arcGain` of the slices are affected per bar.
- **One idea at a time.** A dominant effect is chosen per bar from the effect-mix knobs; `variety` is the chance each affected slice uses a different effect.
- **Tension arc.** `arcGain` ramps intensity across `arcBars` bars (default 4) so fills land at phrase ends. `barInArc = barIndex mod arcBars`; later, anchor to detected phrase boundaries.
- **Smart source picking.** Rearranged slices pull from earlier non-gap slices of similar loudness. TODO: prefer sources whose pitch/spectrum matches; for vocals repeat on a word's attack.
- **Musical divisions.** Repeat/ratchet lengths on 1/8, 1/16, triplets. TODO: `ratchets` is in the data model but not set by the Director yet.
- **Seeded and repeatable.** RNG = `Rng(mixSeed(seed, barIndex))`. Same seed + bar + analysis + params gives the identical pattern: bounces match playback and scrubbing is repeatable. Re-roll = new seed. Locked slices (`locked == true`) are preserved.
- **Classic mode.** `smartness = 0` should reproduce the original chaos for people who like it. TODO: port the original `randomize()` onto the seeded `Rng` (it still has the look-back-only and reverse-needs-offset quirks).
- Knob meaning changes slightly: original probability knobs become relative shares of effect types among affected slices; the new macro controls (Intensity, Space, Variety, Arc, Smartness) set how much and where.

## 7. Engine changes

- True crossfade at slice boundaries using two read heads (old and new) instead of the gain dip; fade length in milliseconds, not samples.
- In-place reverse; tape-stop curves (selectable shapes) instead of one exponential speed; pitch ramps.
- Ratchets on musical divisions.
- A small set of per-slice extras (pitch, gain, pan, filter). Keep the set small.
- Dry/wet mix, mono and stereo layouts, bypass behaviour verified per host, `getTailLengthSeconds`/latency reported correctly.
- Slices as a choice parameter (1, 2, 4 ... 128).

## 8. Editor

- Keep the original knob character (Rearrange, Slices, Silence, Brake, Reverse, Repeat with Instant toggles); add macro knobs Smartness, Intensity, Space, Variety, Arc.
- New pattern view: the bar's waveform with detected onsets, phrases and space zones shaded, and the generated pattern drawn over it, so the user can see why it chose what it chose.
- Per-slice lock, force and override; Seed, Re-roll, Capture (freeze the current bar's pattern), Undo.
- Currently the window is fixed-size with hard-coded radius 34; make it scalable when the pattern view is added.

## 9. Performance and integration (only where it makes sense)

- MIDI: map slices to keys (play a slice on demand); MIDI-out of the generated pattern; sidechain input to drive odds (e.g. duck effects when the sidechain is loud).
- Odd meters and tempo changes: handled by the Timing rewrite.
- Optional, last: multiband mode (each band its own pattern) and independent L/R patterns. They multiply complexity and can smear the stereo image, so they are lowest priority and default off. Modulation outputs (CLAP) only if wanted later.

## 10. Phases and acceptance criteria

1. **Foundation.** Replace position logic with `computeBarTiming`. Seeded `Rng` with Seed parameter; pattern saved in state. Dry/wet, mono support, Slices choice param, crossfades, presets. *Done when:* offline renders of the same project are bit-identical across runs; 6/8, 7/8 and 4/4 bars land on the correct boundaries; loop jumps resync within one block; no per-block position reset when the last-bar-start is missing.
2. **Analyzer.** Integrate `analyzeBar`; add onset snapping, adaptive gaps, Material switch; Smart mode with reported latency. *Done when:* the debug view shows gaps/phrases correctly on the test material (section 11).
3. **Director.** Integrate `generateBar`; Smartness, Intensity, Space, Variety, Arc. *Done when:* the metrics in section 11 pass on the test set.
4. **Editor.** Pattern view, locks/overrides, seed controls, capture/undo.
5. **Sound extras.** Tape-stop curves, ratchets, per-slice pitch/gain/pan/filter.
6. **MIDI, sidechain, optional multiband.**

## 11. Tests

- Core logic: `skeleton/tests/test_core.cpp` (timing, RNG, analyzer, director invariants). Extend it as the core grows.
- Offline harness (to build): render a WAV through the processor at fixed tempo/meter and write a WAV plus a JSON dump of analysis and patterns. Test set: dry vocal, drum loop, bass/synth loop, full mix; keep levels and tempos documented.
- Metrics to assert in CI: share of affected slices that fall in detected gaps (target ~0 in musical mode); affected share per bar within budget; beat-1/opening slice preserved in musical mode; identical output for identical seed; no NaN/denormals; no allocations in `processBlock` (check with a debug allocator hook).
- Manual listening in at least Logic (AU), Reaper (VST3), Ableton (VST3/AU), plus a host that reports poor transport info.

## 12. Real-time rules

No allocation, locks, file or console I/O, `std::rand`, or exceptions in `processBlock`. Preallocate buffers in `prepareToPlay` sized from the actual sample rate and the slowest supported tempo (and report an error or clamp if a bar would exceed the buffer). Use `juce::ScopedNoDenormals`. Parameters via atomics (APVTS raw pointers are fine).

## 13. Open questions to settle in the first session

- Actual `MAXSIZE`, `MAXSLIDES`, `BITSLIDES`, `FADETIME` and what bar length at the slowest tempo they support.
- Parameter ID strings (must stay stable for session compatibility if releasing; consider bumping `ParameterID` version when changing the Slices parameter type).
- How the editor's remaining ~150 lines lay out and paint.
- Whether the repo has a test target/CI (the old README had `ctest`; the new one doesn't mention it).
- Whether to keep Standalone useful (needs an internal clock and a way to load audio).
