#pragma once
// NAM model import: metadata/architecture inspection (cheap, no inference engine) and the
// real inference wrapper around NeuralAmpModelerCore.
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "npb/AmpProcessor.h"

namespace nam
{
class DSP;
}

namespace npb
{
struct NamModelInfo
{
  std::string path;
  std::string fileName;
  std::string sha256;
  std::string formatVersion;
  std::string architecture;            // top-level, e.g. WaveNet / LSTM / Sequential
  std::vector<std::string> subArchitectures; // for containers
  std::size_t weightCount = 0;         // total across containers
  double sampleRate = 0.0;             // 0 = not recorded (old files; NAM assumes 48 kHz)
  bool sampleRateRecorded = false;

  // Architecture details (WaveNet / LSTM) when present
  int receptiveFieldSamples = 0;       // WaveNet: sum over layer arrays of (k-1)*sum(dilations)+1
  int lstmLayers = 0, lstmHidden = 0;
  int wavenetChannels = 0;

  // Metadata (all optional)
  std::string name, modeledBy, gearMake, gearModel, gearType, toneType, trainingDate;
  std::optional<double> loudness;      // as stored by the trainer
  std::optional<double> gain;          // trainer "gain" estimate (0..1)
  std::optional<double> inputLevelDbu; // analog level that maps to 0 dBFS at capture input
  std::optional<double> outputLevelDbu;
  std::optional<double> validationEsr; // training validation ESR if the trainer stored it

  std::vector<std::string> warnings;   // non-fatal issues found while inspecting

  std::string displayName() const;
  // Best-effort amp family classification for test planning (clean/crunch/high-gain...).
  std::string inferredCategory() const;
};

// Throws std::runtime_error if the file is not a parseable NAM model.
NamModelInfo inspectNamFile(const std::string& path);

class NamAmp final : public AmpProcessor
{
public:
  // Loads and validates the model with NeuralAmpModelerCore. Throws on failure.
  explicit NamAmp(const std::string& path);
  ~NamAmp() override;

  std::string name() const override { return mName; }
  double nativeSampleRate() const override { return mNativeRate; }
  void prepare(double sampleRate, int maxBlockSize) override;
  void process(const float* in, float* out, int numSamples) override;

  // Linear gains applied around the model (calibration / loudness normalisation).
  void setInputGainDb(double db) { mInGain = static_cast<float>(dbToGain(db)); }
  void setOutputGainDb(double db) { mOutGain = static_cast<float>(dbToGain(db)); }

  bool hasLoudness() const;
  double loudness() const;

private:
  std::unique_ptr<nam::DSP> mDsp;
  std::string mName;
  double mNativeRate = 48000.0;
  std::vector<float> mScratch;
  float mInGain = 1.0f, mOutGain = 1.0f;
};
} // namespace npb
