#pragma once
// Test-signal generation for analysis, calibration and A/B verification.
#include <string>
#include <vector>

#include "npb/Dsp.h"

namespace npb
{
// Exponential (Farina) sine sweep.
struct Sweep
{
  Signal signal;
  Signal inverse; // inverse filter: conv(signal, inverse) ~= band-limited impulse
  double f1, f2, seconds, fs;
};
Sweep makeLogSweep(double fs, double f1, double f2, double seconds, double amplitudeDbfs);

Signal makeSine(double fs, double freq, double seconds, double amplitudeDbfs, double fadeMs = 10.0);
Signal makeSilence(double fs, double seconds);
Signal makePinkNoise(double fs, double seconds, double rmsDbfs, unsigned seed = 1);

// Labelled region of a longer test programme.
struct Segment
{
  std::string label;
  std::size_t start = 0, end = 0; // samples [start, end)
};

// Synthetic guitar-like DI programme (Karplus-Strong strings with pick transients):
// clean single notes, chords, palm mutes, heavy picking and sustained high-gain style
// riffs. Deterministic. Used for automated QC when the user has no DI recording, and
// always labelled "synthetic" in reports. Peak level is about -6 dBFS for "hard" picking.
struct TestProgramme
{
  Signal signal;
  std::vector<Segment> segments;
  double fs = 48000.0;
};
TestProgramme makeSyntheticGuitarProgramme(double fs, unsigned seed = 7);

// Short click train for loop-back latency measurement.
Signal makeClickTrain(double fs, int clicks, double intervalSec, double amplitudeDbfs);
} // namespace npb
