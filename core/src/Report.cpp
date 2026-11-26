#include "npb/Report.h"

#include <algorithm>
#include <cmath>
#include <sstream>

#include "json.hpp"
#include "npb/Project.h"

using nlohmann::json;

namespace npb
{
namespace
{
json analysisJson(const AnalysisReport& r)
{
  json resp = json::array();
  for (const auto& c : r.response)
    resp.push_back({{"input_level_dbfs", c.inputLevelDbfs}, {"freqs", c.freqs}, {"db", c.db}});
  json harm = json::array();
  for (const auto& h : r.harmonics)
    harm.push_back({{"f0", h.fundamentalHz},
                    {"input_level_dbfs", h.inputLevelDbfs},
                    {"output_fundamental_dbfs", h.outputFundamentalDbfs},
                    {"harmonics_dbc", h.harmonicsDbc},
                    {"thd_percent", h.thdPercent},
                    {"even_odd_db", h.evenOddRatioDb}});
  json gc = json::array();
  for (const auto& p : r.gainCurve)
    gc.push_back({p.inputDbfs, p.outputDbfs});
  return {{"subject", r.subject},
          {"sample_rate", r.sampleRate},
          {"resampled", r.resampled},
          {"response", resp},
          {"harmonics", harm},
          {"gain_curve", gc},
          {"small_signal_gain_db", r.smallSignalGainDb},
          {"compression_db", r.compressionDb},
          {"knee_input_dbfs", r.kneeInputDbfs},
          {"dynamics",
           {{"attack_ms", r.dynamics.attackMs},
            {"overshoot_db", r.dynamics.overshootDb},
            {"recovery_ms", r.dynamics.recoveryMs},
            {"sag_db", r.dynamics.sagDb}}},
          {"noise_floor_dbfs", r.noiseFloorDbfs},
          {"dc_offset", r.dcOffset}};
}

json segJson(const SegmentMetrics& m)
{
  return {{"label", m.label},
          {"esr", m.esr},
          {"esr_pre_emphasis", m.esrPreEmph},
          {"band_mean_abs_db", m.bandMeanAbsDb},
          {"band_max_abs_db", m.bandMaxAbsDb},
          {"envelope_corr", m.envelopeCorr},
          {"envelope_mean_abs_db", m.envelopeMeanAbsDb},
          {"transient_diff_db", m.transientDiffDb},
          {"crest_diff_db", m.crestDiffDb},
          {"loudness_a_lufs", m.loudnessA},
          {"loudness_b_lufs", m.loudnessB}};
}

json comparisonJsonObj(const ComparisonReport& r)
{
  json segs = json::array();
  for (const auto& s : r.segments)
    segs.push_back(segJson(s));
  return {{"latency_samples", r.latencySamples},
          {"align_correlation", r.alignCorrelation},
          {"gain_applied_to_b_db", r.gainAppliedToBDb},
          {"loudness_diff_db", r.loudnessDiffDb},
          {"band_freqs", r.bandFreqs},
          {"band_diff_db", r.bandDiffDb},
          {"overall", segJson(r.overall)},
          {"segments", segs},
          {"verdict", r.verdict},
          {"clipping_in_a", r.clippingInA},
          {"clipping_in_b", r.clippingInB}};
}

json planJsonObj(const RefinementPlan& p)
{
  json s = json::array();
  for (const auto& x : p.suggestions)
    s.push_back({{"area", x.area}, {"parameter", x.parameter}, {"action", x.action}, {"value", x.value},
                 {"confidence", x.confidence}});
  json bands = json::array();
  for (const auto& b : kemperGraphicEqBands())
    bands.push_back(b.freqHz);
  return {{"converged", p.converged},
          {"summary", p.summary},
          {"graphic_eq", {{"band_hz", bands}, {"gain_db", p.eq.gainsDb},
                          {"initial_mean_abs_db", p.eq.initialMeanAbsDb},
                          {"predicted_mean_abs_db", p.eq.residualMeanAbsDb}, {"iterations", p.eq.iterations}}},
          {"suggestions", s}};
}

std::string esc(const std::string& s)
{
  std::string o;
  for (char c : s)
    switch (c)
    {
      case '&': o += "&amp;"; break;
      case '<': o += "&lt;"; break;
      case '>': o += "&gt;"; break;
      case '"': o += "&quot;"; break;
      default: o += c;
    }
  return o;
}

// Minimal log-frequency SVG plot.
std::string svgCurves(const std::vector<double>& freqs, const std::vector<std::vector<double>>& series,
                      const std::vector<std::string>& names, double yMin, double yMax, const std::string& yLabel)
{
  const double W = 720, H = 260, L = 50, R = 10, T = 10, B = 30;
  auto x = [&](double f) { return L + (std::log10(f) - std::log10(20.0)) / (std::log10(20000.0) - std::log10(20.0)) * (W - L - R); };
  auto y = [&](double v) { return T + (yMax - std::clamp(v, yMin, yMax)) / (yMax - yMin) * (H - T - B); };
  const char* colours[] = {"#2a6fdb", "#d9822b", "#1f9d55", "#b83280"};
  std::ostringstream o;
  o.precision(2);
  o << std::fixed;
  o << "<svg viewBox='0 0 " << W << " " << H << "' width='100%' role='img'>";
  for (double f : {50.0, 100.0, 200.0, 500.0, 1000.0, 2000.0, 5000.0, 10000.0})
    o << "<line x1='" << x(f) << "' x2='" << x(f) << "' y1='" << T << "' y2='" << H - B
      << "' stroke='#ddd'/><text x='" << x(f) << "' y='" << H - 10 << "' font-size='10' text-anchor='middle'>"
      << (f >= 1000 ? std::to_string(static_cast<int>(f / 1000)) + "k" : std::to_string(static_cast<int>(f))) << "</text>";
  const double step = (yMax - yMin) / 4;
  for (int i = 0; i <= 4; ++i)
  {
    const double v = yMin + i * step;
    o << "<line x1='" << L << "' x2='" << W - R << "' y1='" << y(v) << "' y2='" << y(v)
      << "' stroke='#eee'/><text x='" << L - 6 << "' y='" << y(v) + 3 << "' font-size='10' text-anchor='end'>" << v
      << "</text>";
  }
  o << "<text x='12' y='" << H / 2 << "' font-size='10' transform='rotate(-90 12 " << H / 2 << ")'>" << esc(yLabel)
    << "</text>";
  for (std::size_t s = 0; s < series.size(); ++s)
  {
    o << "<polyline fill='none' stroke-width='2' stroke='" << colours[s % 4] << "' points='";
    for (std::size_t i = 0; i < std::min(freqs.size(), series[s].size()); ++i)
      o << x(freqs[i]) << "," << y(series[s][i]) << " ";
    o << "'/>";
    o << "<text x='" << L + 10 + 150 * s << "' y='" << T + 12 << "' font-size='11' fill='" << colours[s % 4] << "'>"
      << esc(names[s]) << "</text>";
  }
  o << "</svg>";
  return o.str();
}
} // namespace

std::string analysisToJson(const AnalysisReport& r) { return analysisJson(r).dump(2); }
std::string comparisonToJson(const ComparisonReport& r) { return comparisonJsonObj(r).dump(2); }
std::string refinementToJson(const RefinementPlan& p) { return planJsonObj(p).dump(2); }

std::string modelInfoToJson(const NamModelInfo& i)
{
  auto o = [](const std::optional<double>& v) { return v ? json(*v) : json(nullptr); };
  return json{{"file", i.fileName},
              {"sha256", i.sha256},
              {"version", i.formatVersion},
              {"architecture", i.architecture},
              {"sub_architectures", i.subArchitectures},
              {"weights", i.weightCount},
              {"sample_rate", i.sampleRate},
              {"sample_rate_recorded", i.sampleRateRecorded},
              {"receptive_field_samples", i.receptiveFieldSamples},
              {"name", i.name},
              {"modeled_by", i.modeledBy},
              {"gear_make", i.gearMake},
              {"gear_model", i.gearModel},
              {"gear_type", i.gearType},
              {"tone_type", i.toneType},
              {"category", i.inferredCategory()},
              {"loudness", o(i.loudness)},
              {"input_level_dbu", o(i.inputLevelDbu)},
              {"output_level_dbu", o(i.outputLevelDbu)},
              {"validation_esr", o(i.validationEsr)},
              {"warnings", i.warnings}}
    .dump(2);
}

std::string verificationReportHtml(const VerificationReportInput& in)
{
  std::ostringstream h;
  h.precision(2);
  h << std::fixed;
  h << "<!DOCTYPE html><html><head><meta charset='utf-8'><title>" << esc(in.title)
    << "</title><style>body{font-family:-apple-system,Segoe UI,Helvetica,Arial,sans-serif;max-width:860px;margin:24px "
       "auto;color:#222;padding:0 16px}h1{font-size:22px}h2{font-size:17px;margin-top:28px}table{border-collapse:"
       "collapse;width:100%;font-size:13px}td,th{border-bottom:1px solid #e5e5e5;padding:5px 6px;text-align:left}"
       ".note{background:#f6f8fa;padding:10px 12px;border-radius:6px;font-size:13px}.warn{background:#fff4e5}</style>"
       "</head><body>";
  h << "<h1>" << esc(in.title) << "</h1><p class='note'>Generated " << nowIso8601()
    << " by NAM Profiling Bridge " << NPB_VERSION
    << ". A = original NAM model rendered offline. B = Kemper PROFILER output for the same DI. All values are "
       "measurements; nothing here is an estimate of how it will sound to you — listen to the A/B.</p>";
  if (in.syntheticDi)
    h << "<p class='note warn'>This comparison used the built-in synthetic DI programme. Repeat it with a real DI "
         "recording of your guitar before trusting the result.</p>";
  if (in.model)
  {
    const auto& m = *in.model;
    h << "<h2>Source model</h2><table>"
      << "<tr><th>Name</th><td>" << esc(m.displayName()) << "</td></tr>"
      << "<tr><th>Gear</th><td>" << esc(m.gearMake + " " + m.gearModel) << " (" << esc(m.gearType) << ", "
      << esc(m.inferredCategory()) << ")</td></tr>"
      << "<tr><th>Architecture</th><td>" << esc(m.architecture) << ", " << m.weightCount << " weights, "
      << m.sampleRate << " Hz</td></tr>"
      << "<tr><th>SHA-256</th><td><code>" << m.sha256 << "</code></td></tr></table>";
  }
  if (in.comparison)
  {
    const auto& c = *in.comparison;
    h << "<h2>Result</h2><p>" << esc(c.verdict) << "</p><table><tr><th>Segment</th><th>Mean |&Delta;| band dB</th><th>"
      << "Max |&Delta;| dB</th><th>Envelope corr.</th><th>Envelope &Delta; dB</th><th>Transient &Delta; dB</th><th>ESR"
      << "</th></tr>";
    auto row = [&](const SegmentMetrics& s) {
      h << "<tr><td>" << esc(s.label) << "</td><td>" << s.bandMeanAbsDb << "</td><td>" << s.bandMaxAbsDb << "</td><td>"
        << s.envelopeCorr << "</td><td>" << s.envelopeMeanAbsDb << "</td><td>" << s.transientDiffDb << "</td><td>"
        << s.esr << "</td></tr>";
    };
    row(c.overall);
    for (const auto& s : c.segments)
      row(s);
    h << "</table><p class='note'>Latency compensated: " << c.latencySamples << " samples (correlation "
      << c.alignCorrelation << "). Loudness difference before matching: " << c.loudnessDiffDb << " dB.</p>";
    h << "<h2>Tonal difference (B &minus; A, 1/3 octave)</h2>"
      << svgCurves(c.bandFreqs, {c.bandDiffDb}, {"Kemper minus NAM"}, -12, 12, "dB");
  }
  if (in.analysisNam && in.analysisKemper && !in.analysisNam->response.empty() && !in.analysisKemper->response.empty())
  {
    h << "<h2>Frequency response at each drive level</h2>";
    for (std::size_t l = 0; l < std::min(in.analysisNam->response.size(), in.analysisKemper->response.size()); ++l)
    {
      const auto& a = in.analysisNam->response[l];
      const auto& b = in.analysisKemper->response[l];
      double mx = -1e9, mn = 1e9;
      for (double v : a.db)
      {
        mx = std::max(mx, v);
        mn = std::min(mn, v);
      }
      h << "<p>Input " << a.inputLevelDbfs << " dBFS</p>"
        << svgCurves(a.freqs, {a.db, b.db}, {"NAM", "Kemper"}, std::floor(mn / 6) * 6 - 6, std::ceil(mx / 6) * 6 + 6, "dB");
    }
    h << "<h2>Behaviour</h2><table><tr><th></th><th>NAM</th><th>Kemper</th></tr>";
    auto r2 = [&](const char* label, double a, double b) {
      h << "<tr><td>" << label << "</td><td>" << a << "</td><td>" << b << "</td></tr>";
    };
    const auto& A = *in.analysisNam;
    const auto& B = *in.analysisKemper;
    r2("Compression -60 to -6 dBFS (dB)", A.compressionDb, B.compressionDb);
    r2("Knee input (dBFS)", A.kneeInputDbfs, B.kneeInputDbfs);
    r2("Attack 10-90% (ms)", A.dynamics.attackMs, B.dynamics.attackMs);
    r2("Overshoot (dB)", A.dynamics.overshootDb, B.dynamics.overshootDb);
    r2("Sag (dB)", A.dynamics.sagDb, B.dynamics.sagDb);
    r2("Recovery (ms)", A.dynamics.recoveryMs, B.dynamics.recoveryMs);
    for (std::size_t i = 0; i < std::min(A.harmonics.size(), B.harmonics.size()); ++i)
    {
      std::ostringstream lab;
      lab << "THD % @ " << A.harmonics[i].fundamentalHz << " Hz, " << A.harmonics[i].inputLevelDbfs << " dBFS";
      r2(lab.str().c_str(), A.harmonics[i].thdPercent, B.harmonics[i].thdPercent);
    }
    h << "</table>";
  }
  if (in.plan)
  {
    h << "<h2>Refinement plan</h2><p>" << esc(in.plan->summary) << "</p><table><tr><th>Where</th><th>Parameter</th><th>"
      << "Action</th><th>Confidence</th></tr>";
    for (const auto& s : in.plan->suggestions)
      h << "<tr><td>" << esc(s.area) << "</td><td>" << esc(s.parameter) << "</td><td>" << esc(s.action) << "</td><td>"
        << static_cast<int>(std::lround(s.confidence * 100)) << "%</td></tr>";
    h << "</table>";
  }
  h << "</body></html>";
  return h.str();
}
} // namespace npb
