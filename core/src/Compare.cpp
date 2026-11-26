#include "npb/Compare.h"

#include <algorithm>
#include <cmath>
#include <numeric>
#include <sstream>

#include "npb/Loudness.h"

namespace npb
{
namespace
{
double esr(const Signal& a, const Signal& b, std::size_t s, std::size_t e, bool preEmph)
{
  long double num = 0, den = 0;
  float pa = s > 0 ? a[s - 1] : 0.f, pb = s > 0 ? b[s - 1] : 0.f;
  for (std::size_t i = s; i < e; ++i)
  {
    double x = a[i], y = b[i];
    if (preEmph)
    {
      x = a[i] - 0.85 * pa;
      y = b[i] - 0.85 * pb;
      pa = a[i];
      pb = b[i];
    }
    num += (x - y) * (x - y);
    den += x * x;
  }
  return den > 0 ? static_cast<double>(num / den) : 0.0;
}

std::vector<double> dbEnvelope(const Signal& x, double fs, double winMs)
{
  auto env = rmsEnvelope(x, fs, winMs, winMs / 2);
  for (auto& v : env)
    v = gainToDb(v, -90.0);
  return env;
}

double correlation(const std::vector<double>& a, const std::vector<double>& b)
{
  const std::size_t n = std::min(a.size(), b.size());
  if (n < 2)
    return 0;
  const double ma = std::accumulate(a.begin(), a.begin() + n, 0.0) / n;
  const double mb = std::accumulate(b.begin(), b.begin() + n, 0.0) / n;
  double sab = 0, saa = 0, sbb = 0;
  for (std::size_t i = 0; i < n; ++i)
  {
    sab += (a[i] - ma) * (b[i] - mb);
    saa += (a[i] - ma) * (a[i] - ma);
    sbb += (b[i] - mb) * (b[i] - mb);
  }
  return (saa > 0 && sbb > 0) ? sab / std::sqrt(saa * sbb) : 0.0;
}

Signal highBand(const Signal& x, double fs)
{
  Biquad hp1 = Biquad::highPass(fs, 2000.0), hp2 = Biquad::highPass(fs, 2000.0);
  Signal y(x.size());
  for (std::size_t i = 0; i < x.size(); ++i)
    y[i] = static_cast<float>(hp2.process(hp1.process(x[i])));
  return y;
}

SegmentMetrics measureSegment(const std::string& label, const Signal& a, const Signal& b, std::size_t s, std::size_t e,
                              const CompareOptions& opt)
{
  SegmentMetrics m;
  m.label = label;
  e = std::min({e, a.size(), b.size()});
  if (e <= s + 64)
    return m;
  const Signal sa(a.begin() + static_cast<long>(s), a.begin() + static_cast<long>(e));
  const Signal sb(b.begin() + static_cast<long>(s), b.begin() + static_cast<long>(e));
  m.esr = esr(a, b, s, e, false);
  m.esrPreEmph = esr(a, b, s, e, true);

  const auto bands = octaveBands(opt.bandMinHz, opt.bandMaxHz, 3);
  const std::size_t seg = sa.size() >= 16384 ? 8192 : nextPow2(std::max<std::size_t>(1024, sa.size() / 2));
  const auto la = bandLevelsDb(sa, opt.fs, bands, seg), lb = bandLevelsDb(sb, opt.fs, bands, seg);
  double sum = 0, mx = 0;
  int counted = 0;
  for (std::size_t i = 0; i < bands.size(); ++i)
  {
    if (la[i] < -120 && lb[i] < -120)
      continue; // both silent in this band
    const double d = std::fabs(lb[i] - la[i]);
    sum += d;
    mx = std::max(mx, d);
    ++counted;
  }
  m.bandMeanAbsDb = counted ? sum / counted : 0;
  m.bandMaxAbsDb = mx;

  const auto ea = dbEnvelope(sa, opt.fs, 10.0), eb = dbEnvelope(sb, opt.fs, 10.0);
  m.envelopeCorr = correlation(ea, eb);
  double ed = 0;
  std::size_t en = 0;
  for (std::size_t i = 0; i < std::min(ea.size(), eb.size()); ++i)
    if (ea[i] > -60 || eb[i] > -60) // ignore silence
    {
      ed += std::fabs(ea[i] - eb[i]);
      ++en;
    }
  m.envelopeMeanAbsDb = en ? ed / en : 0;

  const auto ha = dbEnvelope(highBand(sa, opt.fs), opt.fs, 3.0), hb = dbEnvelope(highBand(sb, opt.fs), opt.fs, 3.0);
  double td = 0;
  std::size_t tn = 0;
  for (std::size_t i = 1; i < std::min(ha.size(), hb.size()); ++i)
    if (ha[i] - ha[i - 1] > 3.0) // onset in A
    {
      td += std::fabs(ha[i] - hb[i]);
      ++tn;
    }
  m.transientDiffDb = tn ? td / tn : 0;

  auto crest = [](const Signal& x) { return gainToDb(peakAbs(x) / std::max(1e-12, rms(x))); };
  m.crestDiffDb = crest(sb) - crest(sa);
  m.loudnessA = integratedLoudness(sa, opt.fs);
  m.loudnessB = integratedLoudness(sb, opt.fs);
  return m;
}
} // namespace

std::string describeMatch(const SegmentMetrics& m, const MatchThresholds& t)
{
  std::ostringstream o;
  o.precision(2);
  o << std::fixed;
  std::string tone = m.bandMeanAbsDb <= t.bandMeanExcellent ? "very close"
                     : m.bandMeanAbsDb <= t.bandMeanGood    ? "close"
                     : m.bandMeanAbsDb <= t.bandMeanFair    ? "noticeably different"
                                                            : "clearly different";
  std::string feel = m.envelopeCorr >= t.envCorrExcellent ? "very close" : m.envelopeCorr >= t.envCorrGood ? "close" : "different";
  o << "Tonal balance " << tone << " (mean " << m.bandMeanAbsDb << " dB, max " << m.bandMaxAbsDb
    << " dB per 1/3 octave); dynamics/feel " << feel << " (envelope correlation " << m.envelopeCorr << ", mean "
    << m.envelopeMeanAbsDb << " dB).";
  return o.str();
}

ComparisonReport compareRenders(const Signal& aIn, const Signal& bIn, const CompareOptions& opt,
                                const std::vector<Segment>& segments)
{
  ComparisonReport r;
  r.clippingInA = peakAbs(aIn) >= 0.999;
  r.clippingInB = peakAbs(bIn) >= 0.999;

  // 1. latency alignment (use up to the first 12 s for speed)
  const std::size_t probe = std::min<std::size_t>({aIn.size(), bIn.size(), static_cast<std::size_t>(12 * opt.fs)});
  const Signal pa(aIn.begin(), aIn.begin() + static_cast<long>(probe));
  const Signal pb(bIn.begin(), bIn.begin() + static_cast<long>(probe));
  r.latencySamples = bestLag(pa, pb, static_cast<long>(opt.maxLagMs * opt.fs / 1000.0), &r.alignCorrelation);

  Signal a, b;
  if (r.latencySamples >= 0)
  {
    const auto lag = static_cast<std::size_t>(r.latencySamples);
    const std::size_t n = std::min(aIn.size(), bIn.size() > lag ? bIn.size() - lag : 0);
    a.assign(aIn.begin(), aIn.begin() + static_cast<long>(n));
    b.assign(bIn.begin() + static_cast<long>(lag), bIn.begin() + static_cast<long>(lag + n));
  }
  else
  {
    const auto lag = static_cast<std::size_t>(-r.latencySamples);
    const std::size_t n = std::min(bIn.size(), aIn.size() > lag ? aIn.size() - lag : 0);
    a.assign(aIn.begin() + static_cast<long>(lag), aIn.begin() + static_cast<long>(lag + n));
    b.assign(bIn.begin(), bIn.begin() + static_cast<long>(n));
  }

  // 2. loudness match. Uses ungated K-weighted level: BS.1770's absolute -70 LUFS gate is
  // not scale-invariant (quiet blocks enter/leave the gate when the signal is scaled), which
  // would bias the match. Integrated (gated) loudness is still reported per segment.
  const double la = ungatedLoudness(a, opt.fs), lb = ungatedLoudness(b, opt.fs);
  r.loudnessDiffDb = lb - la;
  if (opt.loudnessMatch && la > -150 && lb > -150)
  {
    r.gainAppliedToBDb = -(lb - la);
    const auto g = static_cast<float>(dbToGain(r.gainAppliedToBDb));
    for (auto& v : b)
      v *= g;
  }

  // 3. whole-signal band difference
  const auto bands = octaveBands(opt.bandMinHz, opt.bandMaxHz, 3);
  const auto bla = bandLevelsDb(a, opt.fs, bands), blb = bandLevelsDb(b, opt.fs, bands);
  for (std::size_t i = 0; i < bands.size(); ++i)
  {
    r.bandFreqs.push_back(bands[i].centre);
    r.bandDiffDb.push_back(blb[i] - bla[i]);
  }

  // 4. metrics
  r.overall = measureSegment("overall", a, b, 0, a.size(), opt);
  for (const auto& s : segments)
  {
    // segment boundaries are in A's timeline; shift if A was trimmed
    const long shift = r.latencySamples < 0 ? r.latencySamples : 0;
    const long s0 = std::max<long>(0, static_cast<long>(s.start) + shift);
    const long s1 = std::max<long>(0, static_cast<long>(s.end) + shift);
    r.segments.push_back(measureSegment(s.label, a, b, static_cast<std::size_t>(s0), static_cast<std::size_t>(s1), opt));
  }
  r.verdict = describeMatch(r.overall);
  if (r.alignCorrelation < 0.3)
    r.verdict += " WARNING: weak alignment correlation — check that both files are renders of the same DI.";
  if (r.clippingInB)
    r.verdict += " WARNING: B contains full-scale samples (possible clipping in the recording chain).";
  return r;
}
} // namespace npb
