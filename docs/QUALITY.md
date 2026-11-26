# Quality control

Sound quality claims are only made from measurements. This document defines the measurements, the thresholds the
app uses for its verdicts, what is automatically tested, and what still has to be validated on hardware.

## Comparison metrics (A = NAM, B = Kemper)

All computed after latency alignment and scale-invariant K-weighted level matching.

| Metric | Meaning | "Excellent" | "Good" |
|---|---|---|---|
| Band mean \|Δ\| | mean absolute 1/3-octave level difference, 40 Hz–16 kHz | ≤ 0.75 dB | ≤ 1.5 dB |
| Band max \|Δ\| | worst 1/3-octave band | reported | |
| Envelope correlation | 10 ms dB envelopes — playing dynamics and feel | ≥ 0.98 | ≥ 0.95 |
| Envelope mean \|Δ\| | level-over-time difference | reported | |
| Transient Δ | high-band (> 2 kHz) onset level difference — pick attack | reported | |
| Crest Δ | peak-to-RMS difference — compression | reported | |
| ESR / ESR pre-emph | sample-level error (NAM's training metric); strict, phase-sensitive | reported | |

Analysis-level comparisons (when the Kemper was measured with the full suite): frequency response at −40/−20/−6 dBFS
input, THD and even/odd balance at 110/440/1000 Hz and two levels, compression −60→−6 dBFS, knee, attack, overshoot,
sag, recovery.

Metrics are reported per segment of the DI (single notes, chords, palm muting, heavy picking, sustained/high-gain) so a
good overall number cannot hide a bad palm-mute response.

## Automated tests (`ctest`, every push, macOS + Windows + Linux)

* DSP correctness: SHA-256 vectors, FFT Parseval/round-trip, delay recovery, BS.1770 reference tone at 44.1/48/96 kHz
  (−3.01 LUFS), WAV round-trips, resampler accuracy (< −80 dB error, no added delay) and alias rejection (> 90 dB),
  partitioned convolution vs direct convolution with irregular block sizes.
* Measurement validity against systems with known answers: a linear filter's measured response matches its analytic
  response within 0.35 dB; symmetric vs asymmetric waveshapers produce the expected odd/even harmonic signatures;
  harmonic amplitude calibration within 0.05 dB; compression of a driven amp vs a linear one.
* Comparison: identical-but-delayed-and-attenuated signals are detected as identical (latency exact, ESR < 1e-6);
  a known EQ difference is detected and the solver's correction reduces it; the EQ solver recovers a known 8-band
  curve within 0.25 dB.
* Real NAM inference: WaveNet, LSTM and the standard A1 WaveNet load and run; output is finite, non-silent and
  **identical across block sizes**; rendering at other rates goes through the resampler; full analysis runs.
* Real-time bridge output is identical to offline rendering; the SRC path runs without dropouts; modes and clip
  counting work.
* Projects: originals untouched (hash checked), JSON round-trip, `.krig` registration rejects non-Rig files, batch
  import isolates bad files, deletion never touches originals.
* `npb qc` on every bundled model: block-size invariance and resampling transparency (< 0.1 dB band error at 44.1 and
  96 kHz).
* Independent Python (numpy/scipy) re-implementation of alignment, level matching and band differences must agree with
  the C++ results (latency exact, level within 0.05 dB, bands within 0.25 dB).
* The desktop app is built and launched headless; every page is rendered to PNG.

## Hardware validation matrix (required before v1.0)

Needs a physical PROFILER. For each model category, profile → refine → verify with a real DI and record the per-segment
metrics in `docs/results/`:

| Category | Example capture | Material |
|---|---|---|
| Clean | Fender-style clean | clean single notes, chords, soft/hard picking |
| Crunch | Plexi-style edge of breakup | chords, single notes, dynamics |
| British | AC30/JCM800-style | chords, riffs |
| High gain | 5150/Rectifier-style | palm mutes, chugs, sustained chords, leads |
| Modern metal | tight boosted high gain | fast palm mutes, low tunings |
| Vintage tube | low-watt vintage combo | dynamics, sag |

For each: OS version, Profiling engine (1.x/2.0), cabinet strategy, overall and per-segment metrics, refinement
iterations, and a blind A/B listening note. Results are published as measured — including the ones that don't match.

## Known limitations

* A Kemper Profile captures the model at one setting; the NAM model itself is also a single-setting capture.
* Profiling relies on the Kemper's own engine. How well any given model profiles cannot be predicted, only measured
  — Kemper's own manual notes that profiles of some software amps can underwhelm.
* Graphic EQ band shapes are modelled (Q not documented); the closed loop compensates by re-measuring.
* Hardware loop measurements include the interface converters; run the loop-back test to keep them in view.
