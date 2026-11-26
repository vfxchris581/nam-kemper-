#include "npb/Loudness.h"

#include <cmath>
#include <algorithm>
#include <numeric>

namespace npb
{
KWeighting::KWeighting(double fs)
{
  { // stage 1: high-frequency shelf (head acoustics)
    const double f0 = 1681.974450955533, G = 3.999843853973347, Q = 0.7071752369554196;
    const double K = std::tan(kPi * f0 / fs), Vh = std::pow(10.0, G / 20.0), Vb = std::pow(Vh, 0.4996667741545416);
    const double a0 = 1.0 + K / Q + K * K;
    shelf.b0 = (Vh + Vb * K / Q + K * K) / a0;
    shelf.b1 = 2.0 * (K * K - Vh) / a0;
    shelf.b2 = (Vh - Vb * K / Q + K * K) / a0;
    shelf.a1 = 2.0 * (K * K - 1.0) / a0;
    shelf.a2 = (1.0 - K / Q + K * K) / a0;
  }
  { // stage 2: RLB high-pass
    const double f0 = 38.13547087602444, Q = 0.5003270373238773;
    const double K = std::tan(kPi * f0 / fs);
    const double a0 = 1.0 + K / Q + K * K;
    highpass.b0 = 1.0;
    highpass.b1 = -2.0;
    highpass.b2 = 1.0;
    highpass.a1 = 2.0 * (K * K - 1.0) / a0;
    highpass.a2 = (1.0 - K / Q + K * K) / a0;
  }
}

namespace
{
std::vector<double> kWeightedSquares(const Signal& x, double fs)
{
  KWeighting k(fs);
  std::vector<double> sq(x.size());
  for (std::size_t i = 0; i < x.size(); ++i)
  {
    const double y = k.process(x[i]);
    sq[i] = y * y;
  }
  return sq;
}
double lufs(double meanSquare) { return meanSquare <= 0 ? -200.0 : -0.691 + 10.0 * std::log10(meanSquare); }
} // namespace

double ungatedLoudness(const Signal& x, double fs)
{
  if (x.empty())
    return -200.0;
  const auto sq = kWeightedSquares(x, fs);
  return lufs(std::accumulate(sq.begin(), sq.end(), 0.0) / sq.size());
}

double integratedLoudness(const Signal& x, double fs)
{
  const auto sq = kWeightedSquares(x, fs);
  const auto block = static_cast<std::size_t>(0.4 * fs);
  const auto hop = block / 4;
  if (sq.size() < block)
    return ungatedLoudness(x, fs);
  // prefix sums for fast block energies
  std::vector<double> pre(sq.size() + 1, 0.0);
  for (std::size_t i = 0; i < sq.size(); ++i)
    pre[i + 1] = pre[i] + sq[i];
  std::vector<double> z;
  for (std::size_t s = 0; s + block <= sq.size(); s += hop)
    z.push_back((pre[s + block] - pre[s]) / block);

  auto gatedMean = [&](double thresholdLufs) {
    double sum = 0;
    std::size_t n = 0;
    for (double v : z)
      if (lufs(v) > thresholdLufs)
      {
        sum += v;
        ++n;
      }
    return n ? sum / n : 0.0;
  };
  const double absMean = gatedMean(-70.0);
  if (absMean <= 0)
    return -200.0;
  const double relThreshold = std::max(-70.0, lufs(absMean) - 10.0); // blocks must pass both gates
  return lufs(gatedMean(relThreshold));
}
} // namespace npb
