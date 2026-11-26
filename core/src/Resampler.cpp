#include "npb/Resampler.h"

#include <algorithm>
#include <cmath>

namespace npb
{
namespace
{
double besselI0(double x)
{
  double sum = 1, term = 1;
  for (int k = 1; k < 50; ++k)
  {
    term *= (x / (2 * k)) * (x / (2 * k));
    sum += term;
    if (term < 1e-12 * sum)
      break;
  }
  return sum;
}
} // namespace

Resampler::Resampler(double inRate, double outRate, int halfTaps, int phases)
: mInRate(inRate)
, mOutRate(outRate)
, mHalf(halfTaps)
, mPhases(phases)
{
  // Cut-off slightly below the lower Nyquist so the transition band sits above 20 kHz
  // for 44.1/48 kHz while still rejecting images/aliases.
  mCutoff = std::min(1.0, outRate / inRate) * 0.91;
  const double beta = 10.0; // ~ -100 dB side lobes
  const double i0b = besselI0(beta);
  const int taps = 2 * mHalf;
  mTable.assign(static_cast<std::size_t>(mPhases + 1) * taps, 0.0f);
  for (int p = 0; p <= mPhases; ++p)
  {
    const double frac = static_cast<double>(p) / mPhases;
    for (int t = 0; t < taps; ++t)
    {
      const double x = (t - mHalf + 1) - frac; // distance from output instant, in input samples
      const double arg = x * mCutoff;
      const double sinc = std::fabs(arg) < 1e-12 ? 1.0 : std::sin(kPi * arg) / (kPi * arg);
      const double r = x / mHalf;
      const double win = std::fabs(r) >= 1.0 ? 0.0 : besselI0(beta * std::sqrt(1 - r * r)) / i0b;
      mTable[static_cast<std::size_t>(p) * taps + t] = static_cast<float>(mCutoff * sinc * win);
    }
  }
  reset();
}

void Resampler::reset()
{
  // (half-1) zeros of pre-history: output k is centred exactly on input time k*step,
  // so the filter adds no delay; the only latency is the look-ahead wait of `half` inputs.
  mHistory.reserve(static_cast<std::size_t>(4 * mHalf) + 65536); // no reallocation on the audio thread
  mHistory.assign(static_cast<std::size_t>(mHalf - 1), 0.0f);
  mTime = static_cast<double>(mHalf - 1);
}

double Resampler::latencyOutputSamples() const { return mHalf * ratio(); }

void Resampler::process(const float* in, std::size_t n, std::vector<float>& out)
{
  mHistory.insert(mHistory.end(), in, in + n);
  const double step = mInRate / mOutRate;
  const int taps = 2 * mHalf;
  while (true)
  {
    const auto base = static_cast<long>(std::floor(mTime));
    const long first = base - (mHalf - 1);
    if (first + taps > static_cast<long>(mHistory.size()))
      break;
    const double frac = mTime - base;
    const double pf = frac * mPhases;
    const int p0 = static_cast<int>(pf);
    const float mix = static_cast<float>(pf - p0);
    const float* c0 = &mTable[static_cast<std::size_t>(p0) * taps];
    const float* c1 = c0 + taps;
    const float* h = &mHistory[static_cast<std::size_t>(first)];
    float acc = 0;
    for (int t = 0; t < taps; ++t)
      acc += h[t] * (c0[t] + mix * (c1[t] - c0[t]));
    out.push_back(acc);
    mTime += step;
  }
  // discard consumed history, keep enough for the next window
  const long keepFrom = static_cast<long>(std::floor(mTime)) - (mHalf - 1);
  if (keepFrom > 0)
  {
    mHistory.erase(mHistory.begin(), mHistory.begin() + keepFrom);
    mTime -= static_cast<double>(keepFrom);
  }
}

Signal Resampler::resampleOffline(const Signal& x, double inRate, double outRate)
{
  if (std::fabs(inRate - outRate) < 1e-9)
    return x;
  Resampler r(inRate, outRate);
  std::vector<float> out;
  out.reserve(static_cast<std::size_t>(x.size() * r.ratio()) + 64);
  r.process(x.data(), x.size(), out);
  Signal tail(static_cast<std::size_t>(2 * r.mHalf + 2), 0.0f);
  r.process(tail.data(), tail.size(), out);
  // The streaming filter is centred: output sample k corresponds to input time k*step
  // after the initial (half-1) offset, so no extra delay compensation is required.
  out.resize(static_cast<std::size_t>(std::lround(x.size() * r.ratio())));
  return out;
}
} // namespace npb
