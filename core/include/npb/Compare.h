#pragma once
// A/B comparison of two renders of the same DI: A = original NAM model, B = Kemper
// result (re-amped through the hardware Profile). Handles latency alignment and
// loudness matching before measuring, so differences reflect tone, not setup.
#include <string>
#include <vector>

#include "npb/Signals.h"

namespace npb
{
struct CompareOptions
{
  double fs = 48000;
  double maxLagMs = 250.0;     // USB/analog round trip can be large
  bool loudnessMatch = true;   // gain-match B to A by integrated loudness
  double bandMinHz = 40.0, bandMaxHz = 16000.0;
};

struct SegmentMetrics
{
  std::string label;
  double esr = 0;              // sum (a-b)^2 / sum a^2 (after alignment and gain match)
  double esrPreEmph = 0;       // same with NAM's 1 - 0.85 z^-1 pre-emphasis
  double bandMeanAbsDb = 0;    // mean |B-A| over 1/3-octave bands
  double bandMaxAbsDb = 0;
  double envelopeCorr = 0;     // correlation of 10 ms dB envelopes (dynamics/feel)
  double envelopeMeanAbsDb = 0;
  double transientDiffDb = 0;  // mean |dB diff| of high-band (>2 kHz) onset envelopes
  double crestDiffDb = 0;      // crest factor B - A
  double loudnessA = 0, loudnessB = 0;
};

struct ComparisonReport
{
  long latencySamples = 0;     // B lags A by this many samples
  double alignCorrelation = 0;
  double gainAppliedToBDb = 0;
  double loudnessDiffDb = 0;   // B - A before matching
  std::vector<double> bandFreqs;
  std::vector<double> bandDiffDb; // B - A per 1/3-octave band (whole signal)
  SegmentMetrics overall;
  std::vector<SegmentMetrics> segments;
  std::string verdict;         // plain-language summary derived from the thresholds below
  bool clippingInB = false;
  bool clippingInA = false;
};

ComparisonReport compareRenders(const Signal& a, const Signal& b, const CompareOptions& opt,
                                const std::vector<Segment>& segments = {});

// Thresholds used for the verdict, documented in docs/QUALITY.md.
struct MatchThresholds
{
  double bandMeanExcellent = 0.75, bandMeanGood = 1.5, bandMeanFair = 3.0; // dB
  double envCorrExcellent = 0.98, envCorrGood = 0.95;
};
std::string describeMatch(const SegmentMetrics& m, const MatchThresholds& t = {});
} // namespace npb
