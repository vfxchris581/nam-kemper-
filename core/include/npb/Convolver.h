#pragma once
// Uniformly partitioned FFT convolution (zero added latency beyond the host block),
// used to place a cabinet IR after amp-only NAM captures during Studio Profiling.
#include <complex>
#include <string>
#include <vector>

#include "npb/Dsp.h"

namespace npb
{
class Convolver
{
public:
  // blockSize must be a power of two (the partition size). Allocates; call off the audio thread.
  void load(const Signal& ir, int blockSize = 64);
  bool loaded() const { return !mParts.empty(); }
  void reset();
  // Real-time safe (no allocation). Any n. Fixed latency of exactly one partition.
  void process(const float* in, float* out, int n);
  int latency() const { return mB; }

private:
  void processPartition();
  int mB = 0;
  std::vector<std::vector<std::complex<double>>> mParts; // IR partitions spectra (size 2B)
  std::vector<std::vector<std::complex<double>>> mFdl;   // frequency-domain delay line
  std::size_t mFdlPos = 0;
  std::vector<double> mInBlock;            // last 2B input samples
  std::vector<std::complex<double>> mX, mAcc; // scratch spectra
  std::vector<float> mInBuf, mOutBuf;      // B samples each
  int mCount = 0;
};

// Load an IR file (mono-summed) and resample to fs if needed; peak-normalises energy.
Signal loadImpulseResponse(const std::string& path, double fs);
} // namespace npb
