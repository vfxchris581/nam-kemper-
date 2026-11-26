#include "npb/BridgeEngine.h"

#include <algorithm>
#include <cmath>

namespace npb
{
BridgeEngine::BridgeEngine() = default;
BridgeEngine::~BridgeEngine() = default;

void BridgeEngine::setModel(std::unique_ptr<AmpProcessor> model) { mModel = std::move(model); }

void BridgeEngine::setCabinet(const Signal& ir)
{
  mCabLoaded = !ir.empty();
  if (mCabLoaded)
    mCab.load(ir, 64);
}

void BridgeEngine::prepare(double deviceRate, int maxBlockSize)
{
  mDeviceRate = deviceRate;
  mMaxBlock = std::max(1, maxBlockSize);
  mScratch.assign(static_cast<std::size_t>(mMaxBlock), 0.0f);
  mLatency = 0;
  mUseSrc = false;
  if (mModel)
  {
    const double native = mModel->nativeSampleRate();
    mUseSrc = native > 0 && std::fabs(native - deviceRate) > 0.5;
    if (mUseSrc)
    {
      mUp = std::make_unique<Resampler>(deviceRate, native);
      mDown = std::make_unique<Resampler>(native, deviceRate);
      mModel->prepare(native, kChunk);
      const std::size_t cap = static_cast<std::size_t>(mMaxBlock) * 8 + 8192;
      mModelIn.clear();
      mModelIn.reserve(cap);
      mModelOut.clear();
      mModelOut.reserve(cap);
      mTmp.assign(kChunk, 0.0f);
      mCarry.clear();
      mCarry.reserve(cap);
      mOutFifo.clear();
      mOutFifo.reserve(cap);
      // Fixed latency: both filters' look-ahead plus one model chunk plus one host block.
      const int prefill = static_cast<int>(std::ceil(mUp->latencyOutputSamples() * deviceRate / native +
                                                     mDown->latencyOutputSamples() + kChunk * deviceRate / native)) +
                          mMaxBlock;
      mOutFifo.assign(static_cast<std::size_t>(prefill), 0.0f);
      mLatency += prefill;
    }
    else
      mModel->prepare(deviceRate, mMaxBlock);
  }
  if (mCabLoaded)
  {
    mCab.reset();
    mLatency += mCab.latency();
  }
  mMeters.resetCounters();
}

void BridgeEngine::runModel(const float* in, float* out, int n)
{
  if (!mUseSrc)
  {
    mModel->process(in, out, n);
    return;
  }
  mModelIn.clear();
  mUp->process(in, static_cast<std::size_t>(n), mModelIn);
  std::size_t pos = 0;
  // process complete chunks; keep the remainder (< kChunk) for the next callback
  auto& carry = mCarry;
  carry.insert(carry.end(), mModelIn.begin(), mModelIn.end());
  while (carry.size() - pos >= static_cast<std::size_t>(kChunk))
  {
    mModel->process(carry.data() + pos, mTmp.data(), kChunk);
    mModelOut.clear();
    mDown->process(mTmp.data(), kChunk, mModelOut);
    mOutFifo.insert(mOutFifo.end(), mModelOut.begin(), mModelOut.end());
    pos += kChunk;
  }
  carry.erase(carry.begin(), carry.begin() + static_cast<long>(pos));
  if (mOutFifo.size() < static_cast<std::size_t>(n))
  {
    mMeters.underruns.fetch_add(1);
    mOutFifo.insert(mOutFifo.begin(), static_cast<std::size_t>(n) - mOutFifo.size(), 0.0f);
  }
  std::copy(mOutFifo.begin(), mOutFifo.begin() + n, out);
  mOutFifo.erase(mOutFifo.begin(), mOutFifo.begin() + n);
}

void BridgeEngine::process(const float* in, float* out, int n)
{
  const float gIn = mInGain.load(std::memory_order_relaxed);
  const float gOut = mOutGain.load(std::memory_order_relaxed);
  const Mode mode = mMode.load(std::memory_order_relaxed);

  // input metering (pre-gain = what the interface delivers)
  float ipk = 0;
  double iss = 0;
  int iclip = 0;
  for (int i = 0; i < n; ++i)
  {
    const float a = std::fabs(in[i]);
    ipk = std::max(ipk, a);
    iss += static_cast<double>(in[i]) * in[i];
    if (a >= 0.999f)
      ++iclip;
  }

  for (int pos = 0; pos < n; pos += mMaxBlock)
  {
    const int m = std::min(mMaxBlock, n - pos);
    float* o = out + pos;
    switch (mode)
    {
      case Mode::Mute: std::fill(o, o + m, 0.0f); break;
      case Mode::Bypass: std::copy(in + pos, in + pos + m, o); break;
      case Mode::TestTone:
        for (int i = 0; i < m; ++i)
        {
          o[i] = static_cast<float>(0.1259 * std::sin(mTonePhase)); // -18 dBFS
          mTonePhase += 2 * kPi * 1000.0 / mDeviceRate;
          if (mTonePhase > 2 * kPi)
            mTonePhase -= 2 * kPi;
        }
        break;
      case Mode::Model:
        if (!mModel)
        {
          std::fill(o, o + m, 0.0f);
          break;
        }
        for (int i = 0; i < m; ++i)
          mScratch[static_cast<std::size_t>(i)] = in[pos + i] * gIn;
        runModel(mScratch.data(), o, m);
        if (mCabLoaded)
        {
          std::copy(o, o + m, mScratch.begin());
          mCab.process(mScratch.data(), o, m);
        }
        for (int i = 0; i < m; ++i)
          o[i] *= gOut;
        break;
    }
  }

  float opk = 0;
  double oss = 0;
  int oclip = 0;
  for (int i = 0; i < n; ++i)
  {
    const float a = std::fabs(out[i]);
    opk = std::max(opk, a);
    oss += static_cast<double>(out[i]) * out[i];
    if (a >= 0.999f)
      ++oclip;
  }
  const double irms = std::sqrt(iss / std::max(1, n)), orms = std::sqrt(oss / std::max(1, n));
  mMeters.inPeakDb.store(static_cast<float>(gainToDb(ipk, -120)));
  mMeters.outPeakDb.store(static_cast<float>(gainToDb(opk, -120)));
  mMeters.inRmsDb.store(static_cast<float>(gainToDb(irms, -120)));
  mMeters.outRmsDb.store(static_cast<float>(gainToDb(orms, -120)));
  if (iclip)
    mMeters.inClips.fetch_add(iclip);
  if (oclip)
    mMeters.outClips.fetch_add(oclip);
  const bool present = irms > 0.001; // -60 dBFS
  mMeters.signalPresent.store(present);
  if (present)
    mMeters.activeSeconds.store(mMeters.activeSeconds.load() + n / mDeviceRate);
}
} // namespace npb
