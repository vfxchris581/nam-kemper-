#include "npb/AmpProcessor.h"

#include <algorithm>
#include <cmath>

#include "npb/Resampler.h"

namespace npb
{
RenderResult renderOffline(AmpProcessor& amp, const Signal& in, double fs, int blockSize)
{
  RenderResult r;
  const double native = amp.nativeSampleRate();
  const bool needSrc = native > 0 && std::fabs(native - fs) > 0.5;
  const double runRate = needSrc ? native : fs;
  const Signal x = needSrc ? Resampler::resampleOffline(in, fs, native) : in;

  amp.prepare(runRate, blockSize);
  Signal y(x.size(), 0.0f);
  for (std::size_t pos = 0; pos < x.size(); pos += blockSize)
  {
    const int n = static_cast<int>(std::min<std::size_t>(blockSize, x.size() - pos));
    amp.process(x.data() + pos, y.data() + pos, n);
  }
  r.output = needSrc ? Resampler::resampleOffline(y, native, fs) : std::move(y);
  r.output.resize(in.size(), 0.0f);
  r.resampled = needSrc;
  r.processedAtRate = runRate;
  return r;
}

namespace
{
class ReferenceAmp final : public AmpProcessor
{
public:
  explicit ReferenceAmp(const ReferenceAmpSettings& s)
  : mS(s)
  {
  }
  std::string name() const override { return mS.linear ? "Reference linear amp" : "Reference waveshaper amp"; }
  void prepare(double fs, int) override
  {
    mPre = dbToGain(mS.preGainDb);
    mPost = dbToGain(mS.postGainDb);
    mLow = Biquad::highPass(fs, mS.lowCutHz > 0 ? mS.lowCutHz : 1.0);
    mHigh = Biquad::lowPass(fs, mS.highCutHz > 0 ? mS.highCutHz : 0.45 * fs);
    mMid = Biquad::peaking(fs, 800.0, mS.midBoostDb, 0.8);
    mDcBlock = Biquad::highPass(fs, 5.0);
    mUseLow = mS.lowCutHz > 0;
    mUseHigh = mS.highCutHz > 0;
  }
  void process(const float* in, float* out, int n) override
  {
    const double offset = std::tanh(mS.bias);
    for (int i = 0; i < n; ++i)
    {
      double x = in[i];
      if (mUseLow)
        x = mLow.process(x);
      x = mMid.process(x);
      if (!mS.linear)
      {
        x = std::tanh(mPre * x + mS.bias) - offset;
        x = mDcBlock.process(x);
      }
      else
        x *= mPre;
      if (mUseHigh)
        x = mHigh.process(x);
      out[i] = static_cast<float>(x * mPost);
    }
  }

private:
  ReferenceAmpSettings mS;
  double mPre = 1, mPost = 1;
  Biquad mLow, mHigh, mMid, mDcBlock;
  bool mUseLow = false, mUseHigh = false;
};
} // namespace

std::unique_ptr<AmpProcessor> makeReferenceAmp(const ReferenceAmpSettings& s) { return std::make_unique<ReferenceAmp>(s); }
} // namespace npb
