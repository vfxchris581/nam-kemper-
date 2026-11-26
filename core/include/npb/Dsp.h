#pragma once
// Basic DSP building blocks used by analysis, comparison and the real-time bridge.
#include <complex>
#include <cstddef>
#include <vector>

namespace npb
{
using Signal = std::vector<float>;
constexpr double kPi = 3.14159265358979323846;

// ---- level helpers ---------------------------------------------------------------
double dbToGain(double db);
double gainToDb(double gain, double floorDb = -200.0);
double rms(const float* x, std::size_t n);
double rms(const Signal& x);
double peakAbs(const Signal& x);

// ---- FFT (iterative radix-2, in place) -------------------------------------------
std::size_t nextPow2(std::size_t n);
void fft(std::vector<std::complex<double>>& data, bool inverse);
// Real signal -> complex spectrum of size nfft (zero padded).
std::vector<std::complex<double>> rfft(const float* x, std::size_t n, std::size_t nfft);
// Full linear convolution / cross-correlation via FFT.
std::vector<double> fftConvolve(const std::vector<double>& a, const std::vector<double>& b);
// Lag (in samples) at which y best matches x (y[n] ~= x[n - lag]); searched in [-maxLag, maxLag].
long bestLag(const Signal& x, const Signal& y, long maxLag, double* correlationOut = nullptr);

// ---- windows ---------------------------------------------------------------------
std::vector<double> hann(std::size_t n);
std::vector<double> blackmanHarris(std::size_t n);

// ---- biquad (RBJ cookbook, transposed direct form II) -----------------------------
struct Biquad
{
  double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
  double z1 = 0, z2 = 0;

  static Biquad lowShelf(double fs, double f0, double gainDb, double q = 0.7071);
  static Biquad highShelf(double fs, double f0, double gainDb, double q = 0.7071);
  static Biquad peaking(double fs, double f0, double gainDb, double q);
  static Biquad highPass(double fs, double f0, double q = 0.7071);
  static Biquad lowPass(double fs, double f0, double q = 0.7071);

  inline double process(double x)
  {
    const double y = b0 * x + z1;
    z1 = b1 * x - a1 * y + z2;
    z2 = b2 * x - a2 * y;
    return y;
  }
  void reset() { z1 = z2 = 0; }
  // Magnitude response (linear) at frequency f.
  double magnitudeAt(double fs, double f) const;
};

// ---- fractional-octave band helpers -------------------------------------------------
struct Band
{
  double centre, lo, hi;
};
// ISO-style 1/N-octave bands between fMin and fMax (centred on 1 kHz).
std::vector<Band> octaveBands(double fMin, double fMax, int fractionsPerOctave);

// Power spectral density (Welch, Hann, 50% overlap) -> per-band level in dB.
std::vector<double> bandLevelsDb(const Signal& x, double fs, const std::vector<Band>& bands,
                                 std::size_t segment = 8192);

// ---- envelope ----------------------------------------------------------------------
// RMS envelope with a window of `windowMs`, hop of `hopMs`.
std::vector<double> rmsEnvelope(const Signal& x, double fs, double windowMs, double hopMs);
} // namespace npb
