#pragma once
// Closed-loop refinement: after the Kemper has profiled the NAM model, measure the
// Kemper re-amp against the NAM render and compute corrections that bring the Profile
// closer. Corrections are expressed in controls the Kemper actually has; the user (or a
// future MIDI automation stage) applies them, re-amps, and the loop repeats until the
// measured difference stops improving.
#include <string>
#include <vector>

#include "npb/Analysis.h"
#include "npb/Compare.h"

namespace npb
{
struct EqBandModel
{
  double freqHz;
  double q;
  double minDb = -12.0, maxDb = 12.0;
};

// Band layout of the Kemper "Graphic Equalizer" effect as documented in the Kemper
// Main Manual (8 bands). The filter Q is not documented: we model peaking bands with
// Q = 1.4 and the closed loop re-measures, so an imperfect shape model only costs
// iterations, never accuracy of the verification.
std::vector<EqBandModel> kemperGraphicEqBands();

struct EqSolution
{
  std::vector<double> gainsDb;      // one per band
  double residualMeanAbsDb = 0;     // predicted remaining mean |error| after correction
  double initialMeanAbsDb = 0;
  int iterations = 0;
};

// Find band gains so that (measured difference + EQ response) -> 0 over the bands,
// using Gauss-Newton on the exact biquad magnitude responses with gain limits.
EqSolution solveCorrectiveEq(const std::vector<double>& freqs, const std::vector<double>& diffDb,
                             const std::vector<EqBandModel>& bands, double fs = 48000.0, double stepDb = 0.1);

struct Suggestion
{
  std::string area;       // "Graphic EQ", "Amp", "Output", "Profiling", ...
  std::string parameter;  // Kemper parameter name as shown on the device
  std::string action;     // human-readable instruction
  double value = 0;       // numeric value where meaningful
  double confidence = 0;  // 0..1, how strongly the measurement supports it
};

struct RefinementPlan
{
  EqSolution eq;
  std::vector<Suggestion> suggestions;
  bool converged = false;  // measured match already within the "excellent" thresholds
  std::string summary;
};

// `cmp` compares A = NAM render with B = Kemper re-amp (B relative to A).
// `delta` (optional) is the difference of full analyses (B - A).
RefinementPlan planRefinement(const ComparisonReport& cmp, const AnalysisDelta* delta = nullptr);

// Iteration history for the convergence display and stopping rule.
struct RefinementIteration
{
  int index;
  double bandMeanAbsDb;
  double envelopeCorr;
  std::vector<double> appliedEqDb;
};
// True when the last iteration improved the band error by less than `minGainDb`.
bool refinementStalled(const std::vector<RefinementIteration>& history, double minGainDb = 0.1);
} // namespace npb
