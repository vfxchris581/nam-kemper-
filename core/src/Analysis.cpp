#include "npb/Analysis.h"

#include <algorithm>
#include <cmath>
#include <complex>
#include <numeric>

namespace npb
{
namespace
{
std::vector<double> toDouble(const Signal& x) { return std::vector<double>(x.begin(), x.end()); }

std::size_t argmaxAbs(const std::vector<double>& v)
{
  std::size_t best = 0;
  for (std::size_t i = 1; i < v.size(); ++i)
    if (std::fabs(v[i]) > std::fabs(v[best]))
      best = i;
  return best;
}

// Window an impulse response around its main peak (linear part only; Farina places
// harmonic distortion products *before* the main peak, so they are excluded).
std::vector<double> windowIr(const std::vector<double>& ir, std::size_t peak, double fs, double preMs, double postMs)
{
  const auto pre = static_cast<std::size_t>(preMs * fs / 1000.0);
  const auto post = static_cast<std::size_t>(postMs * fs / 1000.0);
  const std::size_t start = peak > pre ? peak - pre : 0;
  const std::size_t end = std::min(ir.size(), peak + post);
  std::vector<double> w(end - start);
  const std::size_t fadeIn = std::max<std::size_t>(1, (peak - start) / 2);
  const std::size_t fadeOut = std::max<std::size_t>(1, (end - peak) / 4);
  for (std::size_t i = 0; i < w.size(); ++i)
  {
    double g = 1.0;
    if (i < fadeIn)
      g = 0.5 - 0.5 * std::cos(kPi * i / fadeIn);
    const std::size_t fromEnd = w.size() - 1 - i;
    if (fromEnd < fadeOut)
      g *= 0.5 - 0.5 * std::cos(kPi * fromEnd / fadeOut);
    w[i] = ir[start + i] * g;
  }
  return w;
}

double bandAverageDb(const std::vector<std::complex<double>>& H, const std::vector<std::complex<double>>& R, double fs,
                     std::size_t nfft, const Band& b)
{
  const double binHz = fs / nfft;
  auto k0 = static_cast<std::size_t>(std::ceil(b.lo / binHz));
  auto k1 = static_cast<std::size_t>(std::floor(b.hi / binHz));
  k1 = std::min(k1, nfft / 2);
  if (k1 < k0)
    k0 = k1 = static_cast<std::size_t>(std::lround(b.centre / binHz));
  double eh = 0, er = 0;
  for (std::size_t k = k0; k <= k1; ++k)
  {
    eh += std::norm(H[k]);
    er += std::norm(R[k]);
  }
  return 10.0 * std::log10((eh + 1e-30) / (er + 1e-30));
}
} // namespace

ResponseCurve measureResponse(const SystemFn& system, double fs, double levelDbfs, double sweepSeconds)
{
  const double f1 = 20.0, f2 = std::min(20000.0, 0.45 * fs);
  Sweep sw = makeLogSweep(fs, f1, f2, sweepSeconds, levelDbfs);
  // 0.5 s of silence on both sides so latency and decay tails are captured
  const auto pad = static_cast<std::size_t>(0.5 * fs);
  Signal x(pad, 0.0f);
  x.insert(x.end(), sw.signal.begin(), sw.signal.end());
  x.insert(x.end(), pad, 0.0f);
  const Signal y = system(x);

  const auto inv = toDouble(sw.inverse);
  const auto irY = fftConvolve(toDouble(y), inv);
  const auto irX = fftConvolve(toDouble(x), inv);
  const std::size_t pY = argmaxAbs(irY), pX = argmaxAbs(irX);
  const auto wY = windowIr(irY, pY, fs, 2.0, 120.0);
  const auto wX = windowIr(irX, pX, fs, 2.0, 120.0);

  const std::size_t nfft = nextPow2(std::max(wY.size(), wX.size()) * 2);
  std::vector<std::complex<double>> H(nfft), R(nfft);
  for (std::size_t i = 0; i < wY.size(); ++i)
    H[i] = wY[i];
  for (std::size_t i = 0; i < wX.size(); ++i)
    R[i] = wX[i];
  fft(H, false);
  fft(R, false);

  ResponseCurve c;
  c.inputLevelDbfs = levelDbfs;
  for (const auto& b : octaveBands(30.0, std::min(16000.0, f2 * 0.9), 6))
  {
    c.freqs.push_back(b.centre);
    c.db.push_back(bandAverageDb(H, R, fs, nfft, b));
  }
  return c;
}

HarmonicProfile measureHarmonics(const Signal& y, double fs, double f0, double inputLevelDbfs)
{
  HarmonicProfile h;
  h.fundamentalHz = f0;
  h.inputLevelDbfs = inputLevelDbfs;
  std::size_t n = nextPow2(y.size());
  if (n > y.size())
    n /= 2; // largest power of two that fits
  n = std::min<std::size_t>(n, static_cast<std::size_t>(1) << 16);
  const auto w = blackmanHarris(n);
  std::vector<std::complex<double>> X(n);
  const std::size_t off = y.size() - n;
  double w2 = 0;
  for (std::size_t i = 0; i < n; ++i)
  {
    X[i] = y[off + i] * w[i];
    w2 += w[i] * w[i];
  }
  fft(X, false);
  const double binHz = fs / n;
  auto harmonicAmp = [&](double f) {
    const auto k = static_cast<long>(std::lround(f / binHz));
    double e = 0;
    for (long d = -4; d <= 4; ++d)
    {
      const long kk = k + d;
      if (kk > 0 && kk < static_cast<long>(n / 2))
        e += std::norm(X[static_cast<std::size_t>(kk)]);
    }
    // Parseval: a sine of amplitude A puts (A/2)^2 * N * sum(w^2) of energy in its
    // positive-frequency main lobe, so A = 2 * sqrt(E / (N * sum(w^2))).
    return 2.0 * std::sqrt(e / (static_cast<double>(n) * w2));
  };
  const double a1 = harmonicAmp(f0);
  h.outputFundamentalDbfs = gainToDb(a1);
  double evenE = 0, oddE = 0, distE = 0;
  for (int k = 2; k <= 10; ++k)
  {
    const double f = f0 * k;
    if (f >= fs * 0.48)
      break;
    const double ak = harmonicAmp(f);
    h.harmonicsDbc.push_back(gainToDb(ak / std::max(a1, 1e-20), -160.0));
    distE += ak * ak;
    (k % 2 == 0 ? evenE : oddE) += ak * ak;
  }
  h.thdPercent = 100.0 * std::sqrt(distE) / std::max(a1, 1e-20);
  h.evenOddRatioDb = 10.0 * std::log10((evenE + 1e-30) / (oddE + 1e-30));
  return h;
}

AnalysisReport analyseSystem(const SystemFn& system, const AnalysisOptions& opt, const std::string& subject)
{
  AnalysisReport r;
  r.subject = subject;
  r.sampleRate = opt.fs;
  const double fs = opt.fs;

  for (double lvl : opt.responseLevels)
    r.response.push_back(measureResponse(system, fs, lvl, opt.sweepSeconds));

  // Harmonics: steady sine, analyse the last ~1.3 s (after any compression settles)
  for (double f : opt.harmonicFreqs)
    for (double lvl : opt.harmonicLevels)
    {
      const Signal y = system(makeSine(fs, f, 2.0, lvl, 20.0));
      const auto cut = static_cast<std::size_t>(0.6 * fs);
      const auto tailCut = static_cast<std::size_t>(0.05 * fs);
      Signal steady(y.begin() + static_cast<long>(cut), y.end() - static_cast<long>(tailCut));
      r.harmonics.push_back(measureHarmonics(steady, fs, f, lvl));
    }

  // Gain curve at 440 Hz: one long stepped programme so state carries realistically.
  {
    const double stepSec = 0.35;
    Signal prog;
    std::vector<double> levels;
    for (double lvl = -60.0; lvl <= 0.01; lvl += 3.0)
    {
      levels.push_back(lvl);
      const Signal s = makeSine(fs, 440.0, stepSec, lvl, 0.0);
      prog.insert(prog.end(), s.begin(), s.end());
    }
    const Signal y = system(prog);
    const auto stepN = static_cast<std::size_t>(stepSec * fs);
    for (std::size_t i = 0; i < levels.size(); ++i)
    {
      const std::size_t s0 = i * stepN + stepN / 2; // second half of each step
      const double outRms = rms(y.data() + s0, stepN / 2);
      // sine RMS = peak - 3.01 dB: report peak-equivalent dBFS for both axes
      r.gainCurve.push_back({levels[i], gainToDb(outRms * std::sqrt(2.0))});
    }
    r.smallSignalGainDb = r.gainCurve.front().outputDbfs - r.gainCurve.front().inputDbfs;
    double gainAtMinus6 = r.smallSignalGainDb;
    for (const auto& p : r.gainCurve)
      if (std::fabs(p.inputDbfs + 6.0) < 0.1)
        gainAtMinus6 = p.outputDbfs - p.inputDbfs;
    r.compressionDb = r.smallSignalGainDb - gainAtMinus6;
    r.kneeInputDbfs = r.gainCurve.back().inputDbfs;
    for (std::size_t i = 1; i < r.gainCurve.size(); ++i)
    {
      const double slope = (r.gainCurve[i].outputDbfs - r.gainCurve[i - 1].outputDbfs) /
                           (r.gainCurve[i].inputDbfs - r.gainCurve[i - 1].inputDbfs);
      if (slope < 0.5)
      {
        r.kneeInputDbfs = r.gainCurve[i - 1].inputDbfs;
        break;
      }
    }
  }

  // Dynamics: 220 Hz tone, -30 dBFS for 1 s, -6 dBFS for 1.5 s, -30 dBFS for 1 s.
  {
    const double f = 220.0;
    Signal prog;
    const double lv[3] = {-30.0, -6.0, -30.0}, dur[3] = {1.0, 1.5, 1.0};
    double phase = 0;
    for (int seg = 0; seg < 3; ++seg)
    {
      const auto n = static_cast<std::size_t>(dur[seg] * fs);
      const double a = dbToGain(lv[seg]);
      for (std::size_t i = 0; i < n; ++i)
      {
        prog.push_back(static_cast<float>(a * std::sin(phase)));
        phase += 2 * kPi * f / fs;
      }
    }
    const Signal y = system(prog);
    const double hopMs = 0.5;
    const auto env = rmsEnvelope(y, fs, 1000.0 / f * 2.0, hopMs); // two periods
    auto idx = [&](double sec) { return std::min(env.size() - 1, static_cast<std::size_t>(sec * 1000.0 / hopMs)); };
    const std::size_t stepUp = idx(1.0), stepDown = idx(2.5);
    double steady = 0;
    for (std::size_t i = idx(2.2); i < idx(2.45); ++i)
      steady = std::max(steady, env[i]);
    double earlyLoud = 0;
    for (std::size_t i = idx(1.05); i < idx(1.15); ++i)
      earlyLoud = std::max(earlyLoud, env[i]);
    double pk = 0;
    std::size_t t10 = stepUp, t90 = stepUp;
    bool got10 = false, got90 = false;
    const double base = env[idx(0.9)];
    for (std::size_t i = stepUp; i < stepDown; ++i)
    {
      pk = std::max(pk, env[i]);
      const double frac = (env[i] - base) / std::max(1e-12, steady - base);
      if (!got10 && frac >= 0.1)
      {
        t10 = i;
        got10 = true;
      }
      if (!got90 && frac >= 0.9)
      {
        t90 = i;
        got90 = true;
      }
    }
    r.dynamics.attackMs = (t90 - t10) * hopMs;
    r.dynamics.overshootDb = gainToDb(pk / std::max(steady, 1e-12));
    r.dynamics.sagDb = gainToDb(earlyLoud / std::max(steady, 1e-12));
    const double quietSteady = env[idx(3.4)];
    std::size_t settle = stepDown;
    for (std::size_t i = idx(3.4); i > stepDown; --i)
      if (std::fabs(gainToDb(env[i] / std::max(quietSteady, 1e-12))) > 1.0)
      {
        settle = i;
        break;
      }
    r.dynamics.recoveryMs = (settle - stepDown) * hopMs;
  }

  // Noise / DC with silent input
  {
    const Signal y = system(makeSilence(fs, 1.0));
    const auto skip = static_cast<std::size_t>(0.3 * fs);
    double mean = 0;
    for (std::size_t i = skip; i < y.size(); ++i)
      mean += y[i];
    mean /= std::max<std::size_t>(1, y.size() - skip);
    double var = 0;
    for (std::size_t i = skip; i < y.size(); ++i)
      var += (y[i] - mean) * (y[i] - mean);
    var /= std::max<std::size_t>(1, y.size() - skip);
    r.dcOffset = mean;
    r.noiseFloorDbfs = gainToDb(std::sqrt(var));
  }
  return r;
}

AnalysisReport analyseProcessor(AmpProcessor& amp, const AnalysisOptions& opt)
{
  bool resampled = false;
  SystemFn fn = [&](const Signal& x) {
    auto rr = renderOffline(amp, x, opt.fs);
    resampled = resampled || rr.resampled;
    return rr.output;
  };
  AnalysisReport r = analyseSystem(fn, opt, amp.name());
  r.resampled = resampled;
  return r;
}

AnalysisDelta diffAnalyses(const AnalysisReport& a, const AnalysisReport& b)
{
  AnalysisDelta d;
  const std::size_t levels = std::min(a.response.size(), b.response.size());
  if (levels)
    d.responseFreqs = a.response[0].freqs;
  for (std::size_t l = 0; l < levels; ++l)
  {
    std::vector<double> diff;
    const std::size_t n = std::min(a.response[l].db.size(), b.response[l].db.size());
    for (std::size_t i = 0; i < n; ++i)
      diff.push_back(b.response[l].db[i] - a.response[l].db[i]);
    d.responseDiffDb.push_back(std::move(diff));
  }
  d.compressionDiffDb = b.compressionDb - a.compressionDb;
  d.smallSignalGainDiffDb = b.smallSignalGainDb - a.smallSignalGainDb;
  d.attackDiffMs = b.dynamics.attackMs - a.dynamics.attackMs;
  d.overshootDiffDb = b.dynamics.overshootDb - a.dynamics.overshootDb;
  d.recoveryDiffMs = b.dynamics.recoveryMs - a.dynamics.recoveryMs;
  d.sagDiffDb = b.dynamics.sagDb - a.dynamics.sagDb;
  for (std::size_t i = 0; i < std::min(a.harmonics.size(), b.harmonics.size()); ++i)
  {
    d.thdDiffPercent.push_back(b.harmonics[i].thdPercent - a.harmonics[i].thdPercent);
    d.evenOddDiffDb.push_back(b.harmonics[i].evenOddRatioDb - a.harmonics[i].evenOddRatioDb);
  }
  return d;
}
} // namespace npb
