# Kemper workflow: from .nam to a verified Kemper Profile

The same steps are shown in the app (Conversion Engine page) and by `npb steps`.

## 0. Before you start

* PROFILER OS 14.x and Rig Manager 4.0.53+ recommended (Profiling 2.0). Older OS versions work with the classic engine.
* Import the model (NAM Import) and run the analysis (NAM Model Analyzer).
* If the model has no `input_level_dbu`, enter the level it was captured at. Without it the drive level the Kemper
  sees is an approximation.

## 1. Wiring for profiling

```
Kemper DIRECT OUTPUT / SEND ──► interface line IN  (channel = "Bridge input")
interface line OUT           ──► Kemper RETURN (RETURN 1 on two-return models)
```

Use balanced cables where possible. Monitor through the Kemper's outputs.

## 2. Sample rate and buffer

Set the interface to the model's rate (normally 48 kHz). The pre-flight check turns amber if the app has to resample.
Use the smallest buffer that never drops out (128–256). Latency is tolerated by profiling; dropouts are not.

## 3. Calibrate

Audio Calibration page:

1. Enter the interface's dBu at 0 dBFS for input and output (spec sheet), or measure them.
2. Run the loop-back test (patch output to input) — confirms routing and measures latency.
3. Compute bridge gains. Input gain = interface dBu − model dBu, so a voltage at the interface reaches the model at
   the same digital level as during the NAM capture. Output gain places the model's worst-case peak at −6 dBFS.

## 4. Cabinet strategy

| NAM capture | Kemper result |
|---|---|
| Includes cab + mic | Studio Profile — profile as is |
| Amp only, OS 14+ | Profile without IR → Kemper labels it a **DI Profile**; add an imported IR or merge a cab on the Kemper |
| Amp only, older OS | Load a cab IR in the bridge (Studio Profile), or Direct Amp Profile + merge per the Kemper manual |

## 5–6. Profile

1. Conversion Engine → Load model into bridge → Model mode. All pre-flight checks green (amber is acceptable only for
   items you understand).
2. On the Kemper (or Rig Manager remote profiling) enter Profiling mode. Compare "Reference Amp" and "Kemper Amp".
3. Start profiling. Do not touch levels.
4. Click *Kemper finished profiling*. The post-profiling checks confirm signal was received and there were no clips or
   dropouts during measurement. Any failure → re-profile.

## 7. Refine

Run Kemper *Refine* while playing through the bridge for ~30 s (chords, single notes, palm mutes, soft and hard
picking). Store the Rig. Click *Refine done*.

## 8. Verify (A/B Sound Comparison)

Rewire for re-amping (the Profile is now on the Kemper):

```
interface OUT ──► reamp box ──► Kemper INPUT        Kemper MAIN/DIRECT OUT ──► interface IN
```

or select the Kemper as the audio device and use its USB audio re-amping.

1. Load a DI of your own playing (recommended) or use the synthetic programme (reports flag it).
2. Render NAM (A). Re-amp through Kemper (B).
3. Optional: *Measure Kemper behaviour* runs the full analysis suite through the hardware, enabling compression /
   attack / sag / harmonic comparisons.
4. Compare. Read the per-segment metrics; listen to the loudness-matched A/B.
5. Apply the refinement plan (Graphic EQ in a post-amp slot, Amp parameters), re-amp, compare again. Stop when the
   iteration history reports that improvement has stalled or the verdict is "very close".
6. Save verification (HTML + JSON + Kemper recording go into the project).

## 9. Export

Rig Manager → drag the Rig to the Local Library → export `.krig`. Export Center → *Register Kemper rig*.
The project now links the NAM source, calibration, measurements and the exported Rig.
