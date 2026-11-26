#pragma once
// Abstract mono amp processor. Implemented by the NAM model wrapper (the real thing)
// and by deterministic reference amps used to validate the analysis code in tests.
#include <memory>
#include <string>

#include "npb/Dsp.h"

namespace npb
{
class AmpProcessor
{
public:
  virtual ~AmpProcessor() = default;
  virtual std::string name() const = 0;
  // Rate the processor was trained/designed for; 0 = any rate.
  virtual double nativeSampleRate() const { return 0.0; }
  virtual void prepare(double sampleRate, int maxBlockSize) = 0;
  // in and out must not alias. Real-time safe after prepare().
  virtual void process(const float* in, float* out, int numSamples) = 0;
};

// Render a whole signal through a processor at `fs`, in blocks. If the processor has a
// native rate different from fs, the signal is converted to it and back with the
// high-quality resampler (and the result says so).
struct RenderResult
{
  Signal output;
  bool resampled = false;
  double processedAtRate = 0.0;
};
RenderResult renderOffline(AmpProcessor& amp, const Signal& in, double fs, int blockSize = 512);

// ---- deterministic reference amps (validation only — never shipped as "models") -----
struct ReferenceAmpSettings
{
  double preGainDb = 0.0;   // drive into the non-linearity
  double bias = 0.0;        // asymmetry -> even harmonics
  double postGainDb = 0.0;
  double lowCutHz = 0.0;    // 0 = off
  double highCutHz = 0.0;   // 0 = off
  double midBoostDb = 0.0;  // peaking at 800 Hz
  bool linear = false;      // bypass the waveshaper
};
std::unique_ptr<AmpProcessor> makeReferenceAmp(const ReferenceAmpSettings& s);
} // namespace npb
