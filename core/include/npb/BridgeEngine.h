#pragma once
// The profiling bridge: makes a NAM model behave like a physical reference amp inside the
// Kemper PROFILER's profiling loop.
//
//   Kemper DIRECT OUT/SEND -> interface IN -> [input gain -> NAM -> (cab IR) -> output gain]
//   -> interface OUT -> Kemper RETURN
//
// Deliberately contains no noise gate, limiter, dither or dynamics of any kind: the Kemper
// must "see" only the amp being profiled. Clipping is counted, never hidden.
//
// Threading: configure (setModel / setCabinet / prepare) only while the audio callback is
// detached; process() and the gain/mode setters are real-time safe.
#include <atomic>
#include <memory>

#include "npb/Convolver.h"
#include "npb/NamModel.h"
#include "npb/Resampler.h"

namespace npb
{
struct BridgeMeters
{
  std::atomic<float> inPeakDb{-120.f}, outPeakDb{-120.f}, inRmsDb{-120.f}, outRmsDb{-120.f};
  std::atomic<int> inClips{0}, outClips{0};
  std::atomic<bool> signalPresent{false};
  std::atomic<double> activeSeconds{0.0}; // total time with signal at the input
  std::atomic<int> underruns{0};
  void resetCounters()
  {
    inClips = 0;
    outClips = 0;
    activeSeconds = 0.0;
    underruns = 0;
  }
};

class BridgeEngine
{
public:
  enum class Mode
  {
    Model,    // NAM processing (profiling / refining)
    Bypass,   // straight wire (checks routing and loop gain)
    TestTone, // 1 kHz at -18 dBFS on the output (checks the Kemper RETURN path)
    Mute
  };

  BridgeEngine();
  ~BridgeEngine();

  void setModel(std::unique_ptr<AmpProcessor> model);      // detached only
  void setCabinet(const Signal& ir);                        // detached only; empty = no cab
  void prepare(double deviceRate, int maxBlockSize);        // detached only
  void process(const float* in, float* out, int n);         // audio thread

  void setInputGainDb(float db) { mInGain.store(static_cast<float>(dbToGain(db))); }
  void setOutputGainDb(float db) { mOutGain.store(static_cast<float>(dbToGain(db))); }
  void setMode(Mode m) { mMode.store(m); }
  Mode mode() const { return mMode.load(); }

  bool hasModel() const { return mModel != nullptr; }
  bool resampling() const { return mUseSrc; }
  double deviceRate() const { return mDeviceRate; }
  // Total added latency of the bridge itself (excludes converter/driver latency).
  int latencySamples() const { return mLatency; }

  BridgeMeters& meters() { return mMeters; }

private:
  void runModel(const float* in, float* out, int n);

  std::unique_ptr<AmpProcessor> mModel;
  Convolver mCab;
  bool mCabLoaded = false;
  double mDeviceRate = 48000.0;
  int mMaxBlock = 512;
  int mLatency = 0;

  // sample-rate adaptation (only when device rate != model rate)
  bool mUseSrc = false;
  std::unique_ptr<Resampler> mUp, mDown;
  std::vector<float> mModelIn, mModelOut, mOutFifo, mTmp, mCarry; // capacity reserved in prepare()
  static constexpr int kChunk = 64;

  std::vector<float> mScratch;
  std::atomic<float> mInGain{1.f}, mOutGain{1.f};
  std::atomic<Mode> mMode{Mode::Model};
  double mTonePhase = 0;
  BridgeMeters mMeters;
};
} // namespace npb
