#pragma once
// Objective measurement of an amp processor's (or a recorded device's) behaviour:
// frequency response at several drive levels, harmonic structure, gain/compression
// curve, attack/sag dynamics and noise. The same measurements are run on the NAM model
// and on the Kemper re-amp so they can be compared like for like.
#include <functional>
#include <string>
#include <vector>

#include "npb/AmpProcessor.h"
#include "npb/Signals.h"

namespace npb
{
struct ResponseCurve
{
  double inputLevelDbfs = 0;
  std::vector<double> freqs; // band centres (1/6 octave)
  std::vector<double> db;    // gain in dB (output/input)
};

struct HarmonicProfile
{
  double fundamentalHz = 0;
  double inputLevelDbfs = 0;
  double outputFundamentalDbfs = 0;
  std::vector<double> harmonicsDbc; // H2..H10 relative to fundamental (dBc); index 0 = H2
  double thdPercent = 0;
  double evenOddRatioDb = 0;        // energy(H2,H4..) / energy(H3,H5..)
};

struct GainPoint
{
  double inputDbfs, outputDbfs;
};

struct DynamicsProfile
{
  double attackMs = 0;        // 10%->90% of steady state after a +24 dB step
  double overshootDb = 0;     // envelope peak above steady state after the step
  double recoveryMs = 0;      // time to settle within 1 dB after the step back down
  double sagDb = 0;           // steady-state drop during sustained loud tone vs. its start
};

struct AnalysisReport
{
  std::string subject;
  double sampleRate = 48000;
  std::vector<ResponseCurve> response;   // low / medium / high drive
  std::vector<HarmonicProfile> harmonics; // per (frequency, level)
  std::vector<GainPoint> gainCurve;       // 440 Hz, -60..0 dBFS
  double smallSignalGainDb = 0;
  double compressionDb = 0;   // gain at -60 dBFS minus gain at -6 dBFS
  double kneeInputDbfs = 0;   // input level where incremental slope falls below 0.5
  DynamicsProfile dynamics;
  double noiseFloorDbfs = -200;
  double dcOffset = 0;
  bool resampled = false;     // analysis needed sample-rate conversion
};

// A "system" is anything that maps an input signal to an output signal at fs: a model
// rendered offline, or a hardware loop (play + record) driven by the app.
using SystemFn = std::function<Signal(const Signal&)>;

struct AnalysisOptions
{
  double fs = 48000;
  std::vector<double> responseLevels{-40.0, -20.0, -6.0};
  std::vector<double> harmonicFreqs{110.0, 440.0, 1000.0};
  std::vector<double> harmonicLevels{-30.0, -12.0};
  double sweepSeconds = 4.0;
};

AnalysisReport analyseSystem(const SystemFn& system, const AnalysisOptions& opt, const std::string& subject);
AnalysisReport analyseProcessor(AmpProcessor& amp, const AnalysisOptions& opt);

// Measurement primitives (exposed for tests and the live analyzer)
ResponseCurve measureResponse(const SystemFn& system, double fs, double levelDbfs, double sweepSeconds);
HarmonicProfile measureHarmonics(const Signal& outputSteady, double fs, double f0, double inputLevelDbfs);

// Comparison of two analysis reports (B relative to A).
struct AnalysisDelta
{
  std::vector<double> responseFreqs;
  std::vector<std::vector<double>> responseDiffDb; // per drive level, B - A
  double compressionDiffDb = 0;
  double smallSignalGainDiffDb = 0;
  double attackDiffMs = 0, overshootDiffDb = 0, recoveryDiffMs = 0, sagDiffDb = 0;
  std::vector<double> thdDiffPercent;     // per harmonic profile
  std::vector<double> evenOddDiffDb;
};
AnalysisDelta diffAnalyses(const AnalysisReport& a, const AnalysisReport& b);
} // namespace npb
