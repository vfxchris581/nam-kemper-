#pragma once
// High-quality streaming sample-rate converter (Kaiser-windowed sinc, polyphase table
// with linear interpolation between phases). Used only when the audio device cannot run
// at the model's native rate — the app always prefers running at the model rate so that
// no resampling happens at all.
#include <cstddef>
#include <vector>

#include "npb/Dsp.h"

namespace npb
{
class Resampler
{
public:
  // halfTaps: zero crossings on each side (quality). 32 gives >120 dB stop-band.
  Resampler(double inRate, double outRate, int halfTaps = 32, int phases = 512);

  double ratio() const { return mOutRate / mInRate; }
  // Group delay in output samples introduced by the filter.
  double latencyOutputSamples() const;

  // Streaming: push input, returns produced output samples (appended to `out`).
  void process(const float* in, std::size_t n, std::vector<float>& out);
  void reset();

  // Offline convenience: resample a whole signal, delay-compensated, length = round(n*ratio).
  static Signal resampleOffline(const Signal& x, double inRate, double outRate);

private:
  double mInRate, mOutRate;
  int mHalf, mPhases;
  double mCutoff; // normalised to the input rate (fraction of Nyquist)
  std::vector<float> mTable; // (phases+1) * (2*half)
  std::vector<float> mHistory;
  double mTime = 0.0; // position of next output sample in input-sample units, relative to history start
};
} // namespace npb
