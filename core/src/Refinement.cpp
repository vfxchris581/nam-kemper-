#include "npb/Refinement.h"

#include <algorithm>
#include <cmath>
#include <sstream>

namespace npb
{
std::vector<EqBandModel> kemperGraphicEqBands()
{
  const double f[] = {80, 160, 320, 640, 1250, 2500, 5000, 10000};
  std::vector<EqBandModel> b;
  for (double x : f)
    b.push_back({x, 1.4});
  return b;
}

namespace
{
double eqDbAt(const std::vector<EqBandModel>& bands, const std::vector<double>& g, double fs, double f)
{
  double db = 0;
  for (std::size_t j = 0; j < bands.size(); ++j)
    if (std::fabs(g[j]) > 1e-9)
      db += gainToDb(Biquad::peaking(fs, bands[j].freqHz, g[j], bands[j].q).magnitudeAt(fs, f));
  return db;
}

double meanAbsResidual(const std::vector<double>& freqs, const std::vector<double>& diff,
                       const std::vector<EqBandModel>& bands, const std::vector<double>& g, double fs)
{
  double s = 0;
  for (std::size_t i = 0; i < freqs.size(); ++i)
    s += std::fabs(diff[i] + eqDbAt(bands, g, fs, freqs[i]));
  return freqs.empty() ? 0 : s / freqs.size();
}

// Solve small dense system A x = b (Gaussian elimination with partial pivoting).
std::vector<double> solve(std::vector<std::vector<double>> A, std::vector<double> b)
{
  const std::size_t n = b.size();
  for (std::size_t c = 0; c < n; ++c)
  {
    std::size_t p = c;
    for (std::size_t r = c + 1; r < n; ++r)
      if (std::fabs(A[r][c]) > std::fabs(A[p][c]))
        p = r;
    std::swap(A[c], A[p]);
    std::swap(b[c], b[p]);
    if (std::fabs(A[c][c]) < 1e-12)
      continue;
    for (std::size_t r = c + 1; r < n; ++r)
    {
      const double f = A[r][c] / A[c][c];
      for (std::size_t k = c; k < n; ++k)
        A[r][k] -= f * A[c][k];
      b[r] -= f * b[c];
    }
  }
  std::vector<double> x(n, 0.0);
  for (std::size_t i = n; i-- > 0;)
  {
    double s = b[i];
    for (std::size_t k = i + 1; k < n; ++k)
      s -= A[i][k] * x[k];
    x[i] = std::fabs(A[i][i]) < 1e-12 ? 0.0 : s / A[i][i];
  }
  return x;
}
} // namespace

EqSolution solveCorrectiveEq(const std::vector<double>& freqsIn, const std::vector<double>& diffIn,
                             const std::vector<EqBandModel>& bands, double fs, double stepDb)
{
  // Restrict to the range the EQ can influence.
  std::vector<double> freqs, diff;
  for (std::size_t i = 0; i < std::min(freqsIn.size(), diffIn.size()); ++i)
    if (freqsIn[i] >= 40.0 && freqsIn[i] <= 16000.0)
    {
      freqs.push_back(freqsIn[i]);
      diff.push_back(diffIn[i]);
    }
  EqSolution sol;
  const std::size_t m = bands.size();
  std::vector<double> g(m, 0.0);
  sol.initialMeanAbsDb = meanAbsResidual(freqs, diff, bands, g, fs);
  const double lambda = 0.05; // Levenberg damping keeps gains from fighting each other
  for (int it = 0; it < 30; ++it)
  {
    std::vector<double> r(freqs.size());
    for (std::size_t i = 0; i < freqs.size(); ++i)
      r[i] = diff[i] + eqDbAt(bands, g, fs, freqs[i]);
    std::vector<std::vector<double>> J(freqs.size(), std::vector<double>(m));
    for (std::size_t j = 0; j < m; ++j)
    {
      auto gp = g;
      gp[j] += 0.05;
      for (std::size_t i = 0; i < freqs.size(); ++i)
        J[i][j] = (diff[i] + eqDbAt(bands, gp, fs, freqs[i]) - r[i]) / 0.05;
    }
    std::vector<std::vector<double>> A(m, std::vector<double>(m, 0.0));
    std::vector<double> b(m, 0.0);
    for (std::size_t j = 0; j < m; ++j)
    {
      for (std::size_t k = 0; k < m; ++k)
        for (std::size_t i = 0; i < freqs.size(); ++i)
          A[j][k] += J[i][j] * J[i][k];
      A[j][j] += lambda;
      for (std::size_t i = 0; i < freqs.size(); ++i)
        b[j] -= J[i][j] * r[i];
    }
    const auto delta = solve(A, b);
    double maxStep = 0;
    for (std::size_t j = 0; j < m; ++j)
    {
      const double ng = std::clamp(g[j] + delta[j], bands[j].minDb, bands[j].maxDb);
      maxStep = std::max(maxStep, std::fabs(ng - g[j]));
      g[j] = ng;
    }
    sol.iterations = it + 1;
    if (maxStep < 0.01)
      break;
  }
  for (auto& v : g)
    v = std::round(v / stepDb) * stepDb; // device resolution
  sol.gainsDb = g;
  sol.residualMeanAbsDb = meanAbsResidual(freqs, diff, bands, g, fs);
  return sol;
}

RefinementPlan planRefinement(const ComparisonReport& cmp, const AnalysisDelta* delta)
{
  RefinementPlan p;
  const MatchThresholds t;
  p.converged = cmp.overall.bandMeanAbsDb <= t.bandMeanExcellent && cmp.overall.envelopeCorr >= t.envCorrExcellent;

  const auto bands = kemperGraphicEqBands();
  p.eq = solveCorrectiveEq(cmp.bandFreqs, cmp.bandDiffDb, bands);
  const bool eqWorth = p.eq.initialMeanAbsDb - p.eq.residualMeanAbsDb > 0.2;
  if (eqWorth)
    for (std::size_t j = 0; j < bands.size(); ++j)
      if (std::fabs(p.eq.gainsDb[j]) >= 0.3)
      {
        std::ostringstream o;
        o.precision(1);
        o << std::fixed << (p.eq.gainsDb[j] > 0 ? "Boost " : "Cut ") << std::fabs(p.eq.gainsDb[j]) << " dB";
        const double f = bands[j].freqHz;
        std::ostringstream name;
        if (f >= 1000)
          name << f / 1000.0 << " kHz";
        else
          name << f << " Hz";
        p.suggestions.push_back({"Graphic Equalizer (post-amp slot)", name.str(), o.str(), p.eq.gainsDb[j],
                                 std::min(1.0, std::fabs(p.eq.gainsDb[j]) / 2.0)});
      }

  if (std::fabs(cmp.loudnessDiffDb) >= 0.5)
  {
    std::ostringstream o;
    o.precision(1);
    o << std::fixed << "Kemper is " << std::fabs(cmp.loudnessDiffDb) << " dB " << (cmp.loudnessDiffDb > 0 ? "louder" : "quieter")
      << " than the NAM model at the same input; change Rig/Amp Volume by " << -cmp.loudnessDiffDb << " dB for level-matched A/B.";
    p.suggestions.push_back({"Output", "Amp Volume", o.str(), -cmp.loudnessDiffDb, 0.9});
  }

  if (delta)
  {
    // Compression: positive diff = Kemper compresses more than the NAM model.
    if (std::fabs(delta->compressionDiffDb) >= 1.0)
    {
      std::ostringstream o;
      o.precision(1);
      o << std::fixed << "Kemper compresses " << std::fabs(delta->compressionDiffDb) << " dB "
        << (delta->compressionDiffDb > 0 ? "more" : "less")
        << " than the model between -60 and -6 dBFS input. Try " << (delta->compressionDiffDb > 0 ? "lowering" : "raising")
        << " Amp 'Compressor', then re-measure. If the gain structure itself differs, re-profile with the bridge input "
           "calibration checked rather than compensating.";
      p.suggestions.push_back({"Amp", "Compressor", o.str(), -delta->compressionDiffDb,
                               std::min(1.0, std::fabs(delta->compressionDiffDb) / 4.0)});
    }
    if (std::fabs(delta->overshootDiffDb) >= 0.75 || std::fabs(delta->attackDiffMs) >= 2.0)
    {
      std::ostringstream o;
      o.precision(1);
      o << std::fixed << "Attack differs (overshoot " << delta->overshootDiffDb << " dB, rise time " << delta->attackDiffMs
        << " ms, Kemper minus model). Try " << (delta->overshootDiffDb < 0 ? "raising" : "lowering")
        << " Amp 'Pick' to " << (delta->overshootDiffDb < 0 ? "restore" : "soften") << " the transient.";
      p.suggestions.push_back({"Amp", "Pick", o.str(), -delta->overshootDiffDb, 0.5});
    }
    if (std::fabs(delta->sagDiffDb) >= 0.5 || std::fabs(delta->recoveryDiffMs) >= 30.0)
    {
      std::ostringstream o;
      o.precision(1);
      o << std::fixed << "Sustained-note sag differs by " << delta->sagDiffDb << " dB and recovery by " << delta->recoveryDiffMs
        << " ms. Try " << (delta->sagDiffDb < 0 ? "raising" : "lowering") << " Amp 'Power Sagging'.";
      p.suggestions.push_back({"Amp", "Power Sagging", o.str(), -delta->sagDiffDb, 0.4});
    }
    double evenOdd = 0;
    for (double v : delta->evenOddDiffDb)
      evenOdd += v;
    if (!delta->evenOddDiffDb.empty())
      evenOdd /= delta->evenOddDiffDb.size();
    if (std::fabs(evenOdd) >= 3.0)
    {
      std::ostringstream o;
      o.precision(1);
      o << std::fixed << "Even/odd harmonic balance differs by " << evenOdd
        << " dB on average. This is set by profiling; try 'Tube Shape' / 'Definition' only if A/B listening agrees.";
      p.suggestions.push_back({"Amp", "Tube Shape / Definition", o.str(), evenOdd, 0.25});
    }
  }

  if (cmp.overall.envelopeCorr < t.envCorrGood)
    p.suggestions.push_back({"Profiling", "Refine",
                             "Dynamics differ substantially. Run Kemper 'Refine' again while playing through the bridge "
                             "(chords, single notes and palm mutes for ~30 s), then re-verify.",
                             0, 0.7});

  std::ostringstream s;
  s.precision(2);
  s << std::fixed;
  if (p.converged)
    s << "Measured match is within the 'excellent' thresholds. No correction needed.";
  else
    s << "Corrective EQ predicted to reduce mean band error from " << p.eq.initialMeanAbsDb << " dB to "
      << p.eq.residualMeanAbsDb << " dB. Apply, re-amp, and re-verify (prediction is not a measurement).";
  p.summary = s.str();
  return p;
}

bool refinementStalled(const std::vector<RefinementIteration>& h, double minGainDb)
{
  if (h.size() < 2)
    return false;
  return h[h.size() - 2].bandMeanAbsDb - h.back().bandMeanAbsDb < minGainDb;
}
} // namespace npb
