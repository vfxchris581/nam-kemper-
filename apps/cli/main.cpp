// npb — command-line front end for the NAM Profiling Bridge core.
// Everything the desktop app measures can be reproduced (and scripted) from here.
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <string>
#include <vector>

#include "json.hpp"
#include "npb/Analysis.h"
#include "npb/AudioFile.h"
#include "npb/Compare.h"
#include "npb/NamModel.h"
#include "npb/Project.h"
#include "npb/Refinement.h"
#include "npb/Report.h"
#include "npb/Resampler.h"
#include "npb/Signals.h"
#include "npb/Workflow.h"

using namespace npb;
namespace fs = std::filesystem;

namespace
{
struct Args
{
  std::vector<std::string> pos;
  std::map<std::string, std::string> opt;
  bool has(const std::string& k) const { return opt.count(k) > 0; }
  std::string get(const std::string& k, const std::string& d = "") const
  {
    auto it = opt.find(k);
    return it == opt.end() ? d : it->second;
  }
  double num(const std::string& k, double d) const { return has(k) ? std::stod(get(k)) : d; }
};

Args parse(int argc, char** argv, int from)
{
  Args a;
  for (int i = from; i < argc; ++i)
  {
    std::string s = argv[i];
    if (s.rfind("--", 0) == 0)
    {
      const auto eq = s.find('=');
      if (eq != std::string::npos)
        a.opt[s.substr(2, eq - 2)] = s.substr(eq + 1);
      else if (i + 1 < argc && std::string(argv[i + 1]).rfind("--", 0) != 0)
        a.opt[s.substr(2)] = argv[++i];
      else
        a.opt[s.substr(2)] = "1";
    }
    else
      a.pos.push_back(s);
  }
  return a;
}

void writeFile(const std::string& path, const std::string& text)
{
  std::ofstream o(path, std::ios::binary);
  if (!o)
    throw std::runtime_error("Cannot write " + path);
  o << text;
}

std::vector<Segment> loadSegments(const std::string& path)
{
  std::ifstream in(path);
  if (!in)
    throw std::runtime_error("Cannot read segments file " + path);
  nlohmann::json j;
  in >> j;
  std::vector<Segment> s;
  for (const auto& e : j)
    s.push_back({e.value("label", ""), e.value("start", std::size_t{0}), e.value("end", std::size_t{0})});
  return s;
}

void usage()
{
  std::cout << R"(npb - NAM Profiling Bridge command line

  npb info <model.nam>...                     Inspect models (JSON)
  npb analyze <model.nam> [--rate 48000] [--json out.json]
                                              Full objective analysis of a NAM model
  npb render <model.nam> <di.wav> <out.wav> [--input-gain dB] [--output-gain dB]
                                              Offline render (32-bit float WAV)
  npb gen-di <out.wav> [--rate 48000]         Synthetic labelled DI programme (+ .segments.json)
  npb gen-clicks <out.wav> [--rate 48000]     Click train for loop-back latency tests
  npb compare <nam_render.wav> <kemper.wav> [--segments file.json] [--html report.html]
              [--json out.json] [--model model.nam] [--synthetic]
                                              A/B measurement + refinement plan
  npb qc <model.nam> [--di di.wav]            Engine self-checks (block size, resampling)
  npb steps                                   Print the guided Kemper profiling workflow
  npb library <folder> import <files or folders>...
  npb library <folder> list
  npb library <folder> register-rig <project-id> <rig.krig> [--name "Rig name"]
)";
}

int cmdInfo(const Args& a)
{
  for (const auto& p : a.pos)
    std::cout << modelInfoToJson(inspectNamFile(p)) << "\n";
  return 0;
}

int cmdAnalyze(const Args& a)
{
  if (a.pos.empty())
    throw std::runtime_error("analyze: model path required");
  NamAmp amp(a.pos[0]);
  AnalysisOptions opt;
  opt.fs = a.num("rate", amp.nativeSampleRate());
  const auto r = analyseProcessor(amp, opt);
  const auto js = analysisToJson(r);
  if (a.has("json"))
    writeFile(a.get("json"), js);
  else
    std::cout << js << "\n";
  std::cerr << "compression " << r.compressionDb << " dB, knee " << r.kneeInputDbfs << " dBFS, attack "
            << r.dynamics.attackMs << " ms" << (r.resampled ? " (resampled)" : "") << "\n";
  return 0;
}

int cmdRender(const Args& a)
{
  if (a.pos.size() < 3)
    throw std::runtime_error("render: <model.nam> <di.wav> <out.wav>");
  NamAmp amp(a.pos[0]);
  amp.setInputGainDb(a.num("input-gain", 0.0));
  amp.setOutputGainDb(a.num("output-gain", 0.0));
  const AudioFile di = readWav(a.pos[1]);
  const auto r = renderOffline(amp, di.mono(), di.sampleRate);
  writeWavMono(a.pos[2], r.output, di.sampleRate, WavFormat::Float32);
  std::cerr << "rendered " << r.output.size() << " samples at " << di.sampleRate << " Hz"
            << (r.resampled ? " (model ran at its native rate via resampling)" : "") << ", peak "
            << gainToDb(peakAbs(r.output)) << " dBFS\n";
  return 0;
}

int cmdGenDi(const Args& a)
{
  if (a.pos.empty())
    throw std::runtime_error("gen-di: output path required");
  const auto p = makeSyntheticGuitarProgramme(a.num("rate", 48000));
  writeWavMono(a.pos[0], p.signal, p.fs, WavFormat::Pcm24);
  nlohmann::json segs = nlohmann::json::array();
  for (const auto& s : p.segments)
    segs.push_back({{"label", s.label}, {"start", s.start}, {"end", s.end}});
  writeFile(fs::path(a.pos[0]).replace_extension(".segments.json").string(), segs.dump(2));
  return 0;
}

int cmdGenClicks(const Args& a)
{
  if (a.pos.empty())
    throw std::runtime_error("gen-clicks: output path required");
  const double fs = a.num("rate", 48000);
  writeWavMono(a.pos[0], makeClickTrain(fs, 8, 0.5, -12.0), fs, WavFormat::Pcm24);
  return 0;
}

int cmdCompare(const Args& a)
{
  if (a.pos.size() < 2)
    throw std::runtime_error("compare: <nam_render.wav> <kemper.wav>");
  const AudioFile A = readWav(a.pos[0]), B = readWav(a.pos[1]);
  if (std::abs(A.sampleRate - B.sampleRate) > 0.5)
    throw std::runtime_error("compare: files must share a sample rate (record the Kemper at the render rate)");
  CompareOptions opt;
  opt.fs = A.sampleRate;
  std::vector<Segment> segs;
  if (a.has("segments"))
    segs = loadSegments(a.get("segments"));
  const auto cmp = compareRenders(A.mono(), B.mono(), opt, segs);
  const auto plan = planRefinement(cmp);
  std::cout << cmp.verdict << "\n" << plan.summary << "\n";
  for (const auto& s : plan.suggestions)
    std::cout << "  [" << s.area << "] " << s.parameter << ": " << s.action << "\n";
  if (a.has("json"))
  {
    nlohmann::json j{{"comparison", nlohmann::json::parse(comparisonToJson(cmp))},
                     {"refinement", nlohmann::json::parse(refinementToJson(plan))}};
    writeFile(a.get("json"), j.dump(2));
  }
  if (a.has("html"))
  {
    std::optional<NamModelInfo> info;
    if (a.has("model"))
      info = inspectNamFile(a.get("model"));
    VerificationReportInput in;
    in.title = "NAM vs Kemper verification";
    in.model = info ? &*info : nullptr;
    in.comparison = &cmp;
    in.plan = &plan;
    in.syntheticDi = a.has("synthetic");
    writeFile(a.get("html"), verificationReportHtml(in));
  }
  return 0;
}

int cmdQc(const Args& a)
{
  if (a.pos.empty())
    throw std::runtime_error("qc: model path required");
  const auto info = inspectNamFile(a.pos[0]);
  NamAmp amp(a.pos[0]);
  const double fs = amp.nativeSampleRate();
  Signal di;
  std::vector<Segment> segs;
  if (a.has("di"))
    di = readWav(a.get("di")).mono();
  else
  {
    auto p = makeSyntheticGuitarProgramme(fs);
    di = p.signal;
    segs = p.segments;
  }
  int failures = 0;
  auto report = [&](const std::string& name, bool ok, const std::string& detail) {
    std::cout << (ok ? "[PASS] " : "[FAIL] ") << name << " - " << detail << "\n";
    failures += ok ? 0 : 1;
  };
  const Signal ref = renderOffline(amp, di, fs, 512).output;
  {
    NamAmp b(a.pos[0]);
    const Signal y = renderOffline(b, di, fs, 64).output;
    double mx = 0;
    for (std::size_t i = 0; i < y.size(); ++i)
      mx = std::max(mx, static_cast<double>(std::fabs(y[i] - ref[i])));
    report("block-size invariance", mx < 1e-4, "max |diff| " + std::to_string(mx));
  }
  for (double other : {44100.0, 96000.0})
  {
    if (std::abs(other - fs) < 1)
      continue;
    NamAmp b(a.pos[0]);
    const Signal diOther = Resampler::resampleOffline(di, fs, other);
    const Signal y = Resampler::resampleOffline(renderOffline(b, diOther, other).output, other, fs);
    CompareOptions opt;
    opt.fs = fs;
    const auto c = compareRenders(ref, y, opt, segs);
    report("resampling transparency @" + std::to_string(static_cast<int>(other)), c.overall.bandMeanAbsDb < 0.1,
           "band error " + std::to_string(c.overall.bandMeanAbsDb) + " dB");
  }
  report("output finite and below full scale", peakAbs(ref) < 1.0 && std::isfinite(rms(ref)),
         "peak " + std::to_string(gainToDb(peakAbs(ref))) + " dBFS");
  std::cout << "model: " << info.displayName() << " (" << info.architecture << ", " << info.weightCount << " weights)\n";
  return failures ? 1 : 0;
}

int cmdSteps()
{
  for (const auto& s : profilingSteps())
  {
    std::cout << s.title << "\n";
    for (const auto& i : s.instructions)
      std::cout << "   - " << i << "\n";
    std::cout << "\n";
  }
  return 0;
}

int cmdLibrary(const Args& a)
{
  if (a.pos.size() < 2)
    throw std::runtime_error("library <folder> <import|list|register-rig> ...");
  ProfileLibrary lib(a.pos[0]);
  const std::string sub = a.pos[1];
  if (sub == "import")
  {
    std::vector<std::string> errs;
    const auto ps = lib.importBatch(std::vector<std::string>(a.pos.begin() + 2, a.pos.end()), &errs);
    for (const auto& p : ps)
      std::cout << "imported " << p.id << "  " << p.name << "\n";
    for (const auto& e : errs)
      std::cerr << "error: " << e << "\n";
    return errs.empty() ? 0 : 2;
  }
  if (sub == "list")
  {
    for (const auto& p : lib.list())
      std::cout << p.id << "  [" << toString(p.stage) << "]  " << p.name << "\n";
    return 0;
  }
  if (sub == "register-rig" && a.pos.size() >= 4)
  {
    auto p = lib.load(a.pos[2]);
    const auto r = lib.registerKemperRig(p, a.pos[3], a.get("name"));
    std::cout << "registered " << r.rigName << " (" << r.sha256 << ")\n";
    return 0;
  }
  throw std::runtime_error("unknown library sub-command");
}
} // namespace

int main(int argc, char** argv)
{
  if (argc < 2)
  {
    usage();
    return 1;
  }
  const std::string cmd = argv[1];
  const Args a = parse(argc, argv, 2);
  try
  {
    if (cmd == "info")
      return cmdInfo(a);
    if (cmd == "analyze")
      return cmdAnalyze(a);
    if (cmd == "render")
      return cmdRender(a);
    if (cmd == "gen-di")
      return cmdGenDi(a);
    if (cmd == "gen-clicks")
      return cmdGenClicks(a);
    if (cmd == "compare")
      return cmdCompare(a);
    if (cmd == "qc")
      return cmdQc(a);
    if (cmd == "steps")
      return cmdSteps();
    if (cmd == "library")
      return cmdLibrary(a);
    usage();
    return 1;
  }
  catch (const std::exception& e)
  {
    std::cerr << "error: " << e.what() << "\n";
    return 1;
  }
}
