# NAM Profiling Bridge

Turn **Neural Amp Modeler (.nam)** models into **genuine Kemper PROFILER Profiles** — and prove how close they are.

Desktop application (macOS universal, Windows 10/11 x64) plus a command-line tool, built with C++20, JUCE 8 and
NeuralAmpModelerCore.

![Conversion Engine](docs/images/page3.png)

## How the conversion works (and why it works this way)

Kemper Profiles are a proprietary, undocumented format with no public SDK, so no software can legitimately *write*
a Kemper Profile. This application therefore **never generates `.krig`/`.kipr` files** and never labels anything
else as a Kemper Profile (see [docs/RESEARCH.md](docs/RESEARCH.md)).

Instead it uses the workflow Kemper itself documents for profiling software amps: the NAM model runs in real time as
the *reference amplifier* inside the Kemper's profiling loop.

```
Kemper DIRECT OUT / SEND ──► interface IN ──► [ input calibration ─► NAM model ─► (cab IR) ─► output gain ] ──► interface OUT ──► Kemper RETURN
```

The Kemper sends its profiling signals, "hears" the NAM model exactly as it would hear a tube amp, and builds the
Profile with its own engine (Profiling 2.0 on OS 14). The result is a native Kemper Profile, stored and exported by
Kemper's own software.

The app then **measures** the result: the same DI is rendered through the NAM model (A) and re-amped through the
Kemper Profile (B), latency-aligned, loudness-matched and compared (tonal balance per 1/3 octave, dynamics envelope,
transients, harmonics, compression, sag). A closed-loop refinement solver turns the measured difference into
Kemper-native corrections (8-band Graphic EQ gains, Amp Volume, Compressor / Pick / Power Sagging directions) and the
loop repeats until the measurement stops improving.

Nothing is claimed that isn't measured: every report states the numbers, flags synthetic test material, and the
refinement plan's predictions are labelled as predictions until re-measured.

## The eight sections

| # | Section | What it does |
|---|---------|--------------|
| 1 | NAM Import | Drag-and-drop / batch import; validates with NeuralAmpModelerCore; SHA-256-verified read-only copy; one project per model |
| 2 | NAM Model Analyzer | Architecture (WaveNet, LSTM, ConvNet, Linear, containers), metadata, calibration; measured frequency response at 3 drive levels, harmonics/THD/even-odd, gain curve, compression knee, attack/overshoot/sag/recovery, noise/DC |
| 3 | Conversion Engine | Live NAM reference amp for Kemper profiling: calibrated gains, meters, clip/dropout counters, live pre-flight and post-profiling checks, 9-step guided workflow |
| 4 | Kemper Compatibility | Supported Kemper systems/OS, cabinet strategy (cab in capture / bridge IR / DI Profile), readiness checklist |
| 5 | Audio Calibration | Device and channel routing, interface dBu levels, loop-back latency test, automatic bridge gain computation from measured model headroom |
| 6 | A/B Sound Comparison | DI (your own or a labelled synthetic programme), NAM render, Kemper re-amp/recording, hardware analysis suite, aligned + loudness-matched A/B playback with click-free switching, refinement plan and iteration history |
| 7 | Profile Management | Library of projects: rename, tags, notes, integrity check, stage tracking, delete (never touches originals) |
| 8 | Export Center | Register the `.krig` exported from Rig Manager, HTML/JSON verification reports, WAV renders, project bundle |

## Requirements

* Kemper PROFILER that can create Profiles (Head, Rack, Stage, Power models; Profiler Player from OS 14.0).
  Recommended: **PROFILER OS 14.x** with **Rig Manager 4.0.53+**.
* An audio interface with at least one line input and one line output (for profiling), or Kemper USB audio for
  re-amp verification.
* macOS 11+ (Apple Silicon and Intel) or Windows 10/11 x64.

## Command line

```
npb info model.nam                         # inspect
npb analyze model.nam --json analysis.json # full objective analysis
npb qc model.nam                           # engine self-checks (block size, resampling transparency)
npb gen-di di.wav                          # labelled synthetic DI programme
npb render model.nam di.wav nam.wav
npb compare nam.wav kemper.wav --segments di.segments.json --html report.html --json report.json
npb steps                                  # print the guided Kemper workflow
npb library ~/NPB import ./models/          # batch import into a library
```

## Building

See [docs/BUILDING.md](docs/BUILDING.md). Short version:

```
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure
```

Dependencies (NeuralAmpModelerCore, Eigen, JUCE) are fetched automatically at pinned revisions.

## Documentation

* [docs/RESEARCH.md](docs/RESEARCH.md) — what was verified about NAM and Kemper formats and workflows, with sources
* [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) — components, threading, signal flow
* [docs/KEMPER_WORKFLOW.md](docs/KEMPER_WORKFLOW.md) — the complete profiling and verification procedure
* [docs/QUALITY.md](docs/QUALITY.md) — metrics, thresholds, automated test coverage, the amp-type test matrix
* [docs/BUILDING.md](docs/BUILDING.md) — local builds, CI, signing and notarisation

## Status

Stage 1 — working end to end in software: import, analysis, real-time bridge, calibration, comparison, refinement
solver, library, reports, CLI, CI for macOS/Windows/Linux. **Not yet validated against physical Kemper hardware**:
the hardware loop (profiling, re-amp capture) needs a test session on a real PROFILER before the first release.
See the roadmap in [docs/QUALITY.md](docs/QUALITY.md).

## Licensing notes

* NeuralAmpModelerCore: MIT. Eigen: MPL2.
* JUCE 8 is dual-licensed (AGPLv3 or a commercial JUCE licence). Distributing binaries requires complying with one of
  them; choose before publishing releases.
* "Kemper", "PROFILER" and "Rig Manager" are trademarks of Kemper GmbH. This project is independent and not
  affiliated with or endorsed by Kemper GmbH.
