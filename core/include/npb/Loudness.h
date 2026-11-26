#pragma once
// ITU-R BS.1770-4 loudness (K-weighting + gating), valid at any sample rate.
#include "npb/Dsp.h"

namespace npb
{
// Integrated loudness in LUFS of a mono signal. Returns -inf-like (-200) for silence.
double integratedLoudness(const Signal& x, double fs);
// Momentary-free short helper: K-weighted RMS level (ungated) in LUFS.
double ungatedLoudness(const Signal& x, double fs);
// The K-weighting cascade itself (exposed for meters).
struct KWeighting
{
  Biquad shelf, highpass;
  explicit KWeighting(double fs);
  double process(double x) { return highpass.process(shelf.process(x)); }
};
} // namespace npb
