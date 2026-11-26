#pragma once
// Device I/O for the desktop app. One audio callback, three jobs:
//  - Bridge:   live NAM reference amp for the Kemper profiling loop
//  - Player:   sample-accurate A/B playback of two aligned, loudness-matched renders
//  - Recorder: play a signal out of one output and record one input (re-amp capture,
//              loop-back latency test)
#include <JuceHeader.h>

#include <atomic>

#include "npb/BridgeEngine.h"

class AudioEngine : private juce::AudioIODeviceCallback
{
public:
  enum class Job
  {
    Idle,
    Bridge,
    Player,
    Recorder
  };

  AudioEngine();
  ~AudioEngine() override;

  juce::AudioDeviceManager& deviceManager() { return mDevices; }
  juce::String initialise(const juce::XmlElement* savedState);
  std::unique_ptr<juce::XmlElement> saveState() const { return mDevices.createStateXml(); }

  double sampleRate() const;
  int bufferSize() const;
  bool running() const;

  // Channel routing (0-based device channels)
  void setRouting(int inputChannel, int outputChannel, bool mirrorToOutputPair);
  int inputChannel() const { return mInCh.load(); }
  int outputChannel() const { return mOutCh.load(); }

  // ---- bridge
  npb::BridgeEngine& bridge() { return mBridge; }
  // Reconfigures the bridge safely (detaches the callback while doing so).
  void configureBridge(std::unique_ptr<npb::AmpProcessor> model, const npb::Signal& cabIr);
  void startBridge();

  // ---- player (A/B)
  void setPlayerBuffers(npb::Signal a, npb::Signal b, double fs);
  void play(bool fromStart);
  void stop();
  void selectB(bool b) { mPlayB.store(b); }
  bool isB() const { return mPlayB.load(); }
  bool playing() const { return mPlaying.load(); }
  double playPositionSeconds() const;

  // ---- recorder
  // Plays `out` and records the selected input for out.size() + tailSeconds.
  void startRecording(npb::Signal out, double tailSeconds, std::function<void(npb::Signal)> onDone);
  float recordProgress() const;

  Job job() const { return mJob.load(); }
  void setIdle() { mJob.store(Job::Idle); }

private:
  void audioDeviceIOCallbackWithContext(const float* const* in, int numIn, float* const* out, int numOut, int n,
                                        const juce::AudioIODeviceCallbackContext&) override;
  void audioDeviceAboutToStart(juce::AudioIODevice* device) override;
  void audioDeviceStopped() override;

  juce::AudioDeviceManager mDevices;
  npb::BridgeEngine mBridge;
  bool mBridgeReady = false;
  std::atomic<Job> mJob{Job::Idle};
  std::atomic<int> mInCh{0}, mOutCh{0};
  std::atomic<bool> mMirror{true};
  std::vector<float> mInScratch, mOutScratch;

  // player
  npb::Signal mA, mB;
  double mPlayerRate = 48000;
  std::atomic<bool> mPlaying{false}, mPlayB{false};
  std::atomic<std::size_t> mPlayPos{0};
  float mXfadeGain = 0; // 0 = A, 1 = B; ramped per sample to avoid clicks

  // recorder
  npb::Signal mRecOut, mRecIn;
  std::atomic<std::size_t> mRecPos{0};
  std::size_t mRecTotal = 0;
  std::function<void(npb::Signal)> mRecDone;
  std::atomic<bool> mRecFinished{false};
  class RecPoller;
  std::unique_ptr<juce::Timer> mPoller;
};
