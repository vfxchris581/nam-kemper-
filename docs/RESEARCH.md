# Research: NAM and Kemper formats and workflows

Researched November 2026 before the architecture was designed. Everything the app does follows from these findings.

## Neural Amp Modeler (.nam)

* A `.nam` file is JSON: `version`, `architecture`, `config` (architecture-specific), a flat `weights` array,
  optional `sample_rate`, and optional `metadata` (name, modeled_by, gear make/model/type, tone_type, training date,
  `loudness`, `input_level_dbu`, `output_level_dbu`, training info).
  Source: NAM file specification, https://neural-amp-modeler.readthedocs.io/en/latest/model-file.html
* Container architectures exist: `Sequential` (config.models) and `SlimmableContainer` (config.submodels); every
  child is a complete model and child sample rates must agree with the top level.
* NeuralAmpModelerCore (MIT) is the canonical C++ inference library. Registered architectures at the pinned revision
  (`d3189ed`): WaveNet (incl. A2 fast path and slimmable WaveNet), LSTM, ConvNet, Linear, Sequential,
  SlimmableContainer. It reads `loudness`, `input_level_dbu` and `output_level_dbu`; old files without a sample rate
  are treated as 48 kHz.
* `input_level_dbu` is the analog level that maps to 0 dBFS at the capture input. It is what makes a model respond
  to a real guitar signal at the right drive, so the bridge uses it for calibration.

Implementation consequence: models are loaded only through NeuralAmpModelerCore (no re-implementation of the
network), architecture/metadata inspection is a separate cheap JSON pass, and the app never alters `.nam` files.

## Kemper PROFILER

### Profile file formats

* Rigs are stored as `.kipr` (before OS 7) and `.krig` (OS 7+); Rig Manager converts `.kipr` to `.krig` on import.
  Community analysis suggests `.kipr` uses a MIDI-file container, but no official specification exists.
  Sources: Kemper forum threads 54927 (".kipr vs .krig in Rig Manager") and 11293 ("Why does Kemper use MIDI format
  for the kipr files?").
* There is no public Kemper SDK or API for creating Profiles. Third-party tools only read/edit tags
  (e.g. KIPR Tag Editor) or manage backups (kpa-tools); none create Profiles.

**Conclusion:** generating a native Profile file in software is neither documented nor supported. Writing a file in
that format would be reverse engineering a proprietary format and would risk invalid files — explicitly ruled out by
the project brief. The app therefore never writes Kemper files.

### Supported way to profile software amps

* The Kemper manual documents profiling guitar amp *simulation software*: connect the PROFILER's DIRECT OUTPUT/SEND to
  the audio interface input, route the simulation's output to an interface output, connect that to the PROFILER's
  RETURN input, and disengage any noise gate in the software before profiling.
  Sources: Kemper PROFILER manual (manualslib.de, page 14); Kemper forum thread 47283 "How to profile a VST amp sim".
* The manual also warns that profiles of modelled amps can be "underwhelming" when the software uses techniques that
  don't profile well — which is why this app *measures* the result instead of assuming it.

### Current Kemper software (verified November 2026)

* **PROFILER OS 14** introduced *Profiling 2.0* (public beta March 2026, released as 14.0.x): longer impulse
  responses, authentic gain detection, automatic Definition matching, level-calibrated hardware, and **Smart DI
  Profiling** — profiles made without a cabinet are labelled *DI Profiles* and completed with an imported IR or a
  cabinet merged from another Profile. The **Profiler Player gains profiling** with OS 14.
  Sources: Sonicstate (2026-03-05), Sound On Sound "Kemper's Profiling technology evolves", Premier Guitar
  "Kemper Profiling Technology 2.0".
* OS 14 requires **Rig Manager 4.0.53** or newer (Windows 10 1703+/macOS 10.14+). Profiling 2.0 runs on MK 2
  models and the Player; earlier hardware can use 2.0 Profiles at lower resolution.
  Source: Kemper forum, "OS 14.0.0 Public Beta introducing PROFILING 2.0" (thread 67420).
* OS 9 added USB audio (the PROFILER acts as an audio interface, enabling DAW re-amping) and Rig Manager remote
  profiling. Sources: KVR (OS 9.0 / Rig Manager 3.4 announcement), Guitar World.
* OS 10 added Liquid Profiling (a modelled tone stack layered on a Profile). Source: Guitar World, KVR.

### Kemper controls used by the refinement solver

* Graphic Equalizer effect: 8 bands, fixed frequencies from 80 Hz to 10 kHz (80, 160, 320, 640, 1250, 2500, 5000,
  10000 Hz). Q is not documented; the solver models the bands as peaking filters with Q 1.4 and the closed loop
  re-measures. Source: Kemper forum thread 55909.
* Amp section parameters: Definition, Clarity, Power Sagging, Pick, Compressor, Tube Shape, Tube Bias.
  Source: Kemper manual excerpts (manualslib.de page 44), Kemper forum threads 34228, 64212.

## Design decisions that follow

| Requirement in the brief | Decision |
|---|---|
| "Use actual documented Kemper workflows" | Profiling loop with the NAM model as the reference amp |
| "Never generate invalid files or mislabel files" | No Kemper file writing at all; `.krig` is only registered after Rig Manager exports it |
| "Preserve nonlinear behaviour and dynamics" | The Kemper profiles the live, calibrated, nonlinear model; verification measures dynamics, not just EQ |
| "Iterative optimisation" | Closed loop: measure → Gauss-Newton EQ solve in Kemper's own controls → apply → re-measure, with stall detection |
| "Physical Kemper may be required" | It is: the guided 9-step workflow covers wiring, calibration, profiling, refine, verification and export |
