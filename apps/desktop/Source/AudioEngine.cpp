#include "AudioEngine.h"

#include "npb/Resampler.h"

class AudioEngine::RecPoller : public juce::Timer
{
public:
  explicit RecPoller(AudioEngine& e)
  : mE(e)
  {
  }
  void timerCallback() override
  {
    if (mE.mRecFinished.exchange(false))
    {
      stopTimer();
      mE.mJob.store(Job::Idle);
      if (mE.mRecDone)
        mE.mRecDone(std::move(mE.mRecIn));
    }
  }

private:
  AudioEngine& mE;
};

AudioEngine::AudioEngine() { mPoller = std::make_unique<RecPoller>(*this); }

AudioEngine::~AudioEngine()
{
  mPoller->stopTimer();
  mDevices.removeAudioCallback(this);
  mDevices.closeAudioDevice();
}

juce::String AudioEngine::initialise(const juce::XmlElement* saved)
{
  auto err = mDevices.initialise(2, 2, saved, true);
  mDevices.addAudioCallback(this);
  return err;
}

double AudioEngine::sampleRate() const
{
  auto* d = mDevices.getCurrentAudioDevice();
  return d ? d->getCurrentSampleRate() : 0.0;
}

int AudioEngine::bufferSize() const
{
  auto* d = mDevices.getCurrentAudioDevice();
  return d ? d->getCurrentBufferSizeSamples() : 0;
}

bool AudioEngine::running() const
{
  auto* d = mDevices.getCurrentAudioDevice();
  return d && d->isPlaying();
}

void AudioEngine::setRouting(int in, int out, bool mirror)
{
  mInCh.store(std::max(0, in));
  mOutCh.store(std::max(0, out));
  mMirror.store(mirror);
}

void AudioEngine::configureBridge(std::unique_ptr<npb::AmpProcessor> model, const npb::Signal& cabIr)
{
  mDevices.removeAudioCallback(this); // guarantees the audio thread is not inside process()
  mBridge.setModel(std::move(model));
  mBridge.setCabinet(cabIr);
  if (auto* d = mDevices.getCurrentAudioDevice())
    mBridge.prepare(d->getCurrentSampleRate(), d->getCurrentBufferSizeSamples());
  mBridgeReady = true;
  mDevices.addAudioCallback(this); // re-attaching calls audioDeviceAboutToStart -> prepare again
}

void AudioEngine::startBridge() { mJob.store(Job::Bridge); }

void AudioEngine::audioDeviceAboutToStart(juce::AudioIODevice* d)
{
  const int bs = d->getCurrentBufferSizeSamples();
  mInScratch.assign(static_cast<std::size_t>(bs) * 2, 0.0f);
  mOutScratch.assign(static_cast<std::size_t>(bs) * 2, 0.0f);
  if (mBridgeReady)
    mBridge.prepare(d->getCurrentSampleRate(), bs * 2);
}

void AudioEngine::audioDeviceStopped() {}

void AudioEngine::setPlayerBuffers(npb::Signal a, npb::Signal b, double fs)
{
  stop();
  mDevices.removeAudioCallback(this);
  // Play at the device rate: convert once here (high-quality, offline) rather than per block.
  const double dev = sampleRate() > 0 ? sampleRate() : fs;
  mA = npb::Resampler::resampleOffline(a, fs, dev);
  mB = npb::Resampler::resampleOffline(b, fs, dev);
  mPlayerRate = dev;
  mPlayPos.store(0);
  mDevices.addAudioCallback(this);
}

void AudioEngine::play(bool fromStart)
{
  if (fromStart)
    mPlayPos.store(0);
  mJob.store(Job::Player);
  mPlaying.store(true);
}

void AudioEngine::stop()
{
  mPlaying.store(false);
  if (mJob.load() == Job::Player)
    mJob.store(Job::Idle);
}

double AudioEngine::playPositionSeconds() const { return mPlayPos.load() / mPlayerRate; }

void AudioEngine::startRecording(npb::Signal out, double tailSeconds, std::function<void(npb::Signal)> onDone)
{
  mDevices.removeAudioCallback(this);
  const double fs = sampleRate() > 0 ? sampleRate() : 48000.0;
  mRecOut = std::move(out);
  mRecTotal = mRecOut.size() + static_cast<std::size_t>(tailSeconds * fs);
  mRecIn.assign(mRecTotal, 0.0f);
  mRecPos.store(0);
  mRecDone = std::move(onDone);
  mRecFinished.store(false);
  mJob.store(Job::Recorder);
  mDevices.addAudioCallback(this);
  mPoller->startTimerHz(20);
}

float AudioEngine::recordProgress() const
{
  return mRecTotal ? static_cast<float>(mRecPos.load()) / static_cast<float>(mRecTotal) : 0.0f;
}

void AudioEngine::audioDeviceIOCallbackWithContext(const float* const* in, int numIn, float* const* out, int numOut,
                                                   int n, const juce::AudioIODeviceCallbackContext&)
{
  for (int c = 0; c < numOut; ++c)
    if (out[c])
      juce::FloatVectorOperations::clear(out[c], n);
  if (static_cast<std::size_t>(n) > mInScratch.size())
    return; // device changed block size without notice; skip safely

  const int ic = mInCh.load(), oc = mOutCh.load();
  const float* inCh = (ic < numIn && in[ic]) ? in[ic] : nullptr;
  float* outCh = (oc < numOut && out[oc]) ? out[oc] : nullptr;
  float* mirrorCh = (mMirror.load() && oc + 1 < numOut) ? out[oc + 1] : nullptr;

  if (inCh)
    std::copy(inCh, inCh + n, mInScratch.begin());
  else
    std::fill(mInScratch.begin(), mInScratch.begin() + n, 0.0f);

  switch (mJob.load())
  {
    case Job::Idle: break;
    case Job::Bridge:
      mBridge.process(mInScratch.data(), mOutScratch.data(), n);
      if (outCh)
        std::copy(mOutScratch.begin(), mOutScratch.begin() + n, outCh);
      // The mirror output only carries the bridge when explicitly wired as a pair; during
      // profiling only the RETURN channel is used.
      break;
    case Job::Player:
    {
      if (!mPlaying.load())
        break;
      std::size_t pos = mPlayPos.load();
      const float target = mPlayB.load() ? 1.0f : 0.0f;
      const float step = 1.0f / 480.0f; // 10 ms crossfade at 48 kHz
      for (int i = 0; i < n; ++i, ++pos)
      {
        if (pos >= mA.size() || pos >= mB.size())
        {
          mPlaying.store(false);
          break;
        }
        mXfadeGain += juce::jlimit(-step, step, target - mXfadeGain);
        const float v = mA[pos] * (1.0f - mXfadeGain) + mB[pos] * mXfadeGain;
        if (outCh)
          outCh[i] = v;
        if (mirrorCh)
          mirrorCh[i] = v;
      }
      mPlayPos.store(pos);
      break;
    }
    case Job::Recorder:
    {
      std::size_t pos = mRecPos.load();
      for (int i = 0; i < n && pos < mRecTotal; ++i, ++pos)
      {
        if (outCh)
          outCh[i] = pos < mRecOut.size() ? mRecOut[pos] : 0.0f;
        mRecIn[pos] = mInScratch[static_cast<std::size_t>(i)];
      }
      mRecPos.store(pos);
      if (pos >= mRecTotal)
      {
        mJob.store(Job::Idle);
        mRecFinished.store(true);
      }
      break;
    }
  }
}
