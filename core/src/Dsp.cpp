#include "npb/Dsp.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace npb
{
double dbToGain(double db) { return std::pow(10.0, db / 20.0); }

double gainToDb(double gain, double floorDb)
{
  if (gain <= 0.0)
    return floorDb;
  return std::max(floorDb, 20.0 * std::log10(gain));
}

double rms(const float* x, std::size_t n)
{
  if (n == 0)
    return 0.0;
  long double acc = 0;
  for (std::size_t i = 0; i < n; ++i)
    acc += static_cast<long double>(x[i]) * x[i];
  return std::sqrt(static_cast<double>(acc / n));
}

double rms(const Signal& x) { return rms(x.data(), x.size()); }

double peakAbs(const Signal& x)
{
  double p = 0;
  for (float v : x)
    p = std::max(p, static_cast<double>(std::fabs(v)));
  return p;
}

std::size_t nextPow2(std::size_t n)
{
  std::size_t p = 1;
  while (p < n)
    p <<= 1;
  return p;
}

void fft(std::vector<std::complex<double>>& a, bool inverse)
{
  const std::size_t n = a.size();
  if (n == 0 || (n & (n - 1)) != 0)
    throw std::invalid_argument("fft size must be a power of two");
  for (std::size_t i = 1, j = 0; i < n; ++i)
  {
    std::size_t bit = n >> 1;
    for (; j & bit; bit >>= 1)
      j ^= bit;
    j ^= bit;
    if (i < j)
      std::swap(a[i], a[j]);
  }
  for (std::size_t len = 2; len <= n; len <<= 1)
  {
    const double ang = 2 * kPi / static_cast<double>(len) * (inverse ? 1 : -1);
    const std::complex<double> wlen(std::cos(ang), std::sin(ang));
    for (std::size_t i = 0; i < n; i += len)
    {
      std::complex<double> w(1);
      for (std::size_t k = 0; k < len / 2; ++k)
      {
        const auto u = a[i + k];
        const auto v = a[i + k + len / 2] * w;
        a[i + k] = u + v;
        a[i + k + len / 2] = u - v;
        w *= wlen;
      }
    }
  }
  if (inverse)
    for (auto& v : a)
      v /= static_cast<double>(n);
}

std::vector<std::complex<double>> rfft(const float* x, std::size_t n, std::size_t nfft)
{
  std::vector<std::complex<double>> c(nfft);
  for (std::size_t i = 0; i < std::min(n, nfft); ++i)
    c[i] = x[i];
  fft(c, false);
  return c;
}

std::vector<double> fftConvolve(const std::vector<double>& a, const std::vector<double>& b)
{
  if (a.empty() || b.empty())
    return {};
  const std::size_t outLen = a.size() + b.size() - 1;
  const std::size_t n = nextPow2(outLen);
  std::vector<std::complex<double>> A(n), B(n);
  for (std::size_t i = 0; i < a.size(); ++i)
    A[i] = a[i];
  for (std::size_t i = 0; i < b.size(); ++i)
    B[i] = b[i];
  fft(A, false);
  fft(B, false);
  for (std::size_t i = 0; i < n; ++i)
    A[i] *= B[i];
  fft(A, true);
  std::vector<double> out(outLen);
  for (std::size_t i = 0; i < outLen; ++i)
    out[i] = A[i].real();
  return out;
}

long bestLag(const Signal& x, const Signal& y, long maxLag, double* correlationOut)
{
  // corr[k] = sum_n y[n] * x[n - k]  -> convolve y with reversed x.
  std::vector<double> xr(x.rbegin(), x.rend());
  std::vector<double> yd(y.begin(), y.end());
  const auto c = fftConvolve(yd, xr);
  // index of lag 0 is x.size()-1
  const long zero = static_cast<long>(x.size()) - 1;
  long best = 0;
  double bestVal = -1e300;
  for (long k = -maxLag; k <= maxLag; ++k)
  {
    const long idx = zero + k;
    if (idx < 0 || idx >= static_cast<long>(c.size()))
      continue;
    if (c[idx] > bestVal)
    {
      bestVal = c[idx];
      best = k;
    }
  }
  if (correlationOut)
  {
    const double ex = rms(x) * std::sqrt(static_cast<double>(x.size()));
    const double ey = rms(y) * std::sqrt(static_cast<double>(y.size()));
    *correlationOut = (ex > 0 && ey > 0) ? bestVal / (ex * ey) : 0.0;
  }
  return best;
}

std::vector<double> hann(std::size_t n)
{
  std::vector<double> w(n);
  for (std::size_t i = 0; i < n; ++i)
    w[i] = 0.5 - 0.5 * std::cos(2 * kPi * i / static_cast<double>(n));
  return w;
}

std::vector<double> blackmanHarris(std::size_t n)
{
  std::vector<double> w(n);
  for (std::size_t i = 0; i < n; ++i)
  {
    const double t = 2 * kPi * i / static_cast<double>(n);
    w[i] = 0.35875 - 0.48829 * std::cos(t) + 0.14128 * std::cos(2 * t) - 0.01168 * std::cos(3 * t);
  }
  return w;
}

// ---- Biquad -------------------------------------------------------------------------
namespace
{
Biquad normalise(double b0, double b1, double b2, double a0, double a1, double a2)
{
  Biquad q;
  q.b0 = b0 / a0;
  q.b1 = b1 / a0;
  q.b2 = b2 / a0;
  q.a1 = a1 / a0;
  q.a2 = a2 / a0;
  return q;
}
} // namespace

Biquad Biquad::lowShelf(double fs, double f0, double gainDb, double q)
{
  const double A = std::pow(10.0, gainDb / 40.0), w0 = 2 * kPi * f0 / fs;
  const double c = std::cos(w0), alpha = std::sin(w0) / (2 * q), s = 2 * std::sqrt(A) * alpha;
  return normalise(A * ((A + 1) - (A - 1) * c + s), 2 * A * ((A - 1) - (A + 1) * c), A * ((A + 1) - (A - 1) * c - s),
                   (A + 1) + (A - 1) * c + s, -2 * ((A - 1) + (A + 1) * c), (A + 1) + (A - 1) * c - s);
}

Biquad Biquad::highShelf(double fs, double f0, double gainDb, double q)
{
  const double A = std::pow(10.0, gainDb / 40.0), w0 = 2 * kPi * f0 / fs;
  const double c = std::cos(w0), alpha = std::sin(w0) / (2 * q), s = 2 * std::sqrt(A) * alpha;
  return normalise(A * ((A + 1) + (A - 1) * c + s), -2 * A * ((A - 1) + (A + 1) * c), A * ((A + 1) + (A - 1) * c - s),
                   (A + 1) - (A - 1) * c + s, 2 * ((A - 1) - (A + 1) * c), (A + 1) - (A - 1) * c - s);
}

Biquad Biquad::peaking(double fs, double f0, double gainDb, double q)
{
  const double A = std::pow(10.0, gainDb / 40.0), w0 = 2 * kPi * f0 / fs;
  const double c = std::cos(w0), alpha = std::sin(w0) / (2 * q);
  return normalise(1 + alpha * A, -2 * c, 1 - alpha * A, 1 + alpha / A, -2 * c, 1 - alpha / A);
}

Biquad Biquad::highPass(double fs, double f0, double q)
{
  const double w0 = 2 * kPi * f0 / fs, c = std::cos(w0), alpha = std::sin(w0) / (2 * q);
  return normalise((1 + c) / 2, -(1 + c), (1 + c) / 2, 1 + alpha, -2 * c, 1 - alpha);
}

Biquad Biquad::lowPass(double fs, double f0, double q)
{
  const double w0 = 2 * kPi * f0 / fs, c = std::cos(w0), alpha = std::sin(w0) / (2 * q);
  return normalise((1 - c) / 2, 1 - c, (1 - c) / 2, 1 + alpha, -2 * c, 1 - alpha);
}

double Biquad::magnitudeAt(double fs, double f) const
{
  const double w = 2 * kPi * f / fs;
  const std::complex<double> z1(std::cos(-w), std::sin(-w));
  const std::complex<double> z2 = z1 * z1;
  const auto num = b0 + b1 * z1 + b2 * z2;
  const auto den = 1.0 + a1 * z1 + a2 * z2;
  return std::abs(num / den);
}

// ---- bands --------------------------------------------------------------------------
std::vector<Band> octaveBands(double fMin, double fMax, int n)
{
  std::vector<Band> bands;
  const double half = std::pow(2.0, 1.0 / (2.0 * n));
  for (int k = -10 * n; k <= 10 * n; ++k)
  {
    const double fc = 1000.0 * std::pow(2.0, static_cast<double>(k) / n);
    if (fc < fMin || fc > fMax)
      continue;
    bands.push_back({fc, fc / half, fc * half});
  }
  return bands;
}

std::vector<double> bandLevelsDb(const Signal& x, double fs, const std::vector<Band>& bands, std::size_t seg)
{
  std::vector<double> psd(seg / 2 + 1, 0.0);
  const auto w = hann(seg);
  std::size_t count = 0;
  if (x.size() < seg)
  {
    // single zero-padded segment
    std::vector<std::complex<double>> c(seg);
    for (std::size_t i = 0; i < x.size(); ++i)
      c[i] = x[i] * w[i * seg / std::max<std::size_t>(1, x.size())];
    fft(c, false);
    for (std::size_t k = 0; k < psd.size(); ++k)
      psd[k] += std::norm(c[k]);
    count = 1;
  }
  else
  {
    for (std::size_t start = 0; start + seg <= x.size(); start += seg / 2)
    {
      std::vector<std::complex<double>> c(seg);
      for (std::size_t i = 0; i < seg; ++i)
        c[i] = x[start + i] * w[i];
      fft(c, false);
      for (std::size_t k = 0; k < psd.size(); ++k)
        psd[k] += std::norm(c[k]);
      ++count;
    }
  }
  std::vector<double> out;
  out.reserve(bands.size());
  const double binHz = fs / static_cast<double>(seg);
  for (const auto& b : bands)
  {
    double e = 0;
    const auto k0 = static_cast<std::size_t>(std::ceil(b.lo / binHz));
    const auto k1 = std::min(psd.size() - 1, static_cast<std::size_t>(std::floor(b.hi / binHz)));
    for (std::size_t k = k0; k <= k1; ++k)
      e += psd[k];
    if (k1 < k0) // band narrower than a bin: take the nearest bin
      e = psd[std::min(psd.size() - 1, static_cast<std::size_t>(std::lround(b.centre / binHz)))];
    out.push_back(10.0 * std::log10(e / std::max<std::size_t>(1, count) + 1e-30));
  }
  return out;
}

std::vector<double> rmsEnvelope(const Signal& x, double fs, double windowMs, double hopMs)
{
  const auto win = std::max<std::size_t>(1, static_cast<std::size_t>(fs * windowMs / 1000.0));
  const auto hop = std::max<std::size_t>(1, static_cast<std::size_t>(fs * hopMs / 1000.0));
  std::vector<double> env;
  for (std::size_t s = 0; s + win <= x.size(); s += hop)
    env.push_back(rms(x.data() + s, win));
  return env;
}
} // namespace npb
