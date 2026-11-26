# Architecture

```
apps/desktop  (JUCE 8 GUI)        apps/cli (npb)            tests (30 tests, ~23k checks)
      │                                  │                          │
      └──────────────┬───────────────────┴──────────────────────────┘
                     ▼
              core / npb_core  (C++20, no JUCE dependency)
                     │
                     ▼
        NeuralAmpModelerCore (MIT) + Eigen      ← fetched at pinned revisions
```

Everything that measures, decides or transforms audio lives in `core/` and is shared by the GUI, the CLI and the
tests, so what the app shows is exactly what CI verifies.

## core/ modules

| Module | Responsibility |
|---|---|
| `Dsp` | FFT, FFT convolution/cross-correlation, windows, RBJ biquads, fractional-octave bands, Welch band levels, envelopes |
| `AudioFile` | WAV read (PCM 16/24/32, float 32/64, extensible) and write (16/24-bit PCM, 32-bit float) |
| `Resampler` | Kaiser-windowed sinc polyphase resampler, streaming and offline; zero added delay offline (tested < −80 dB error, > 90 dB alias rejection) |
| `Loudness` | ITU-R BS.1770-4 K-weighting at any rate, integrated (gated) and ungated loudness |
| `NamModel` | `.nam` inspection (architecture tree, weights, receptive field, metadata, warnings) and `NamAmp`, the NeuralAmpModelerCore wrapper |
| `AmpProcessor` | Processor interface, offline rendering at the model's native rate, deterministic reference amps for validating measurements |
| `Signals` | Log sweeps + inverse filters, sines, pink noise, click trains, labelled synthetic guitar DI programme |
| `Analysis` | Response at 3 drive levels (Farina deconvolution, harmonic products excluded), harmonics/THD/even-odd, gain curve, compression/knee, attack/overshoot/sag/recovery, noise/DC; works on any `SystemFn` (model or hardware loop) |
| `Compare` | Latency alignment, scale-invariant K-weighted level matching, ESR (± pre-emphasis), 1/3-octave differences, envelope correlation, transient and crest differences, per-segment metrics, verdict |
| `Refinement` | Kemper Graphic-EQ model, damped Gauss-Newton solver on exact biquad responses, Amp-parameter suggestions from analysis deltas, stall detection |
| `Calibration` | dBu-based bridge gains, headroom-driven output gain, loop-back latency analysis |
| `Convolver` | Uniformly partitioned FFT convolution (real-time safe) for cabinet IRs |
| `BridgeEngine` | The real-time reference-amp chain with meters, clip/dropout counters, test tone/bypass/mute, streaming SRC fallback |
| `Workflow` | The 9 guided steps and live pre-flight / post-profiling checks |
| `Project` | Projects, library, read-only verified NAM copies, `.krig` registration, integrity checks, JSON persistence |
| `Report` | JSON exports and the self-contained HTML verification report with SVG plots |
| `Sha256` | File hashing for integrity |

## Real-time design (BridgeEngine)

* No gate, limiter, dither or dynamics processing — the Kemper must profile only the model.
* No allocation in `process()`: buffers, resampler history and convolver scratch are reserved in `prepare()`.
* Model, cab IR and sample rate are only changed while the audio callback is detached
  (`AudioEngine::configureBridge` removes and re-adds the callback), so there is no lock on the audio thread.
* Gains and mode are atomics. Meters and counters are atomics read by a UI timer.
* Preferred mode is **device rate = model rate** (no resampling). If they differ, a fixed-latency streaming SRC path
  is used and the pre-flight check warns. Real-time output is verified sample-identical to offline rendering in the
  test suite.

## Desktop app

* `AudioEngine` owns the `AudioDeviceManager` and one callback with three jobs: Bridge, Player (A/B with a 10 ms
  crossfade between aligned, loudness-matched buffers) and Recorder (play out / record in for re-amps and loop-back).
* `AppState` holds the library, current project, cached measurements, and runs long jobs on a worker thread with
  results delivered on the message thread.
* Hardware measurements reuse the same `analyseSystem()` as model analysis, with a `SystemFn` that plays each test
  signal through the Kemper and aligns the recording.
* `--screenshots <dir>` renders every page to PNG (used for the docs and as a CI smoke test).

## Data on disk

```
<Documents>/NAM Profiling Bridge/Library/<project-id>/
    project.json            stage, calibration, cabinet mode, verifications, registered rigs, notes, tags
    source_<model>.nam      read-only copy, SHA-256 verified against the original
    analysis_nam.json       model analysis
    analysis_kemper.json    hardware analysis of the Kemper Profile
    cab_<ir>.wav            cabinet IR used by the bridge (if any)
    verification/           HTML + JSON reports, Kemper recordings
    kemper/<rig>.krig       Rig exported by Kemper Rig Manager (registered, never written by the app)
```
