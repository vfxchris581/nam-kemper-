// Automated tests. Measurement code is validated against systems with known answers
// (linear filters, symmetric/asymmetric waveshapers, pure delays) and the real NAM
// inference engine is exercised with NeuralAmpModelerCore's example models.
#include <filesystem>
#include <fstream>

#include "TestFramework.h"
#include "npb/Analysis.h"
#include "npb/AudioFile.h"
#include "npb/BridgeEngine.h"
#include "npb/Calibration.h"
#include "npb/Compare.h"
#include "npb/Convolver.h"
#include "npb/Loudness.h"
#include "npb/NamModel.h"
#include "npb/Project.h"
#include "npb/Refinement.h"
#include "npb/Report.h"
#include "npb/Resampler.h"
#include "npb/Sha256.h"
#include "npb/Signals.h"
#include "npb/Workflow.h"

using namespace npb;
namespace fs = std::filesystem;

#ifndef NPB_TEST_DATA
#define NPB_TEST_DATA "tests/data"
#endif
static std::string data(const std::string& f) { return std::string(NPB_TEST_DATA) + "/" + f; }
static fs::path tmpDir()
{
  auto p = fs::temp_directory_path() / "npb_tests";
  fs::create_directories(p);
  return p;
}

// ---------------------------------------------------------------- DSP basics
TEST(sha256_known_vectors)
{
  CHECK(sha256Hex(std::string("")) == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
  CHECK(sha256Hex(std::string("abc")) == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
  CHECK(sha256Hex(std::string(1000, 'a')) == "41edece42d63e8d9bf515a9ba6932e1c20cbc9f5a5d134645adb5db1b9737ea3");
}

TEST(fft_roundtrip_and_parseval)
{
  std::vector<std::complex<double>> x(1024);
  for (std::size_t i = 0; i < x.size(); ++i)
    x[i] = std::sin(0.1 * i) + 0.3 * std::cos(0.77 * i);
  auto y = x;
  fft(y, false);
  double et = 0, ef = 0;
  for (std::size_t i = 0; i < x.size(); ++i)
  {
    et += std::norm(x[i]);
    ef += std::norm(y[i]);
  }
  CHECK_NEAR(ef / x.size(), et, 1e-6 * et);
  fft(y, true);
  for (std::size_t i = 0; i < x.size(); ++i)
    CHECK_NEAR(y[i].real(), x[i].real(), 1e-9);
}

TEST(best_lag_finds_delay)
{
  const Signal x = makePinkNoise(48000, 1.0, -20, 3);
  Signal y(x.size() + 377, 0.0f);
  for (std::size_t i = 0; i < x.size(); ++i)
    y[i + 377] = x[i] * 0.5f;
  double corr = 0;
  CHECK(bestLag(x, y, 2000, &corr) == 377);
  CHECK(corr > 0.95);
}

TEST(loudness_bs1770_reference_tone)
{
  // BS.1770: a 997 Hz sine at 0 dBFS (mono, one channel) measures -3.01 LUFS.
  for (double fs : {44100.0, 48000.0, 96000.0})
  {
    const Signal s = makeSine(fs, 997.0, 5.0, 0.0, 0.0);
    CHECK_NEAR(integratedLoudness(s, fs), -3.01, 0.05);
    const Signal q = makeSine(fs, 997.0, 5.0, -20.0, 0.0);
    CHECK_NEAR(integratedLoudness(q, fs), -23.01, 0.05);
  }
}

TEST(wav_roundtrip_all_formats)
{
  const Signal x = makeSine(44100, 440, 0.25, -6.0);
  for (auto fmt : {WavFormat::Pcm16, WavFormat::Pcm24, WavFormat::Float32})
  {
    const auto p = (tmpDir() / "rt.wav").string();
    writeWavMono(p, x, 44100, fmt);
    const AudioFile f = readWav(p);
    CHECK(f.sampleRate == 44100);
    CHECK(f.numFrames() == x.size());
    const double tol = fmt == WavFormat::Pcm16 ? 1e-4 : 1e-6;
    for (std::size_t i = 0; i < x.size(); i += 97)
      CHECK_NEAR(f.channels[0][i], x[i], tol);
  }
}

TEST(resampler_preserves_tone_and_timing)
{
  for (auto [a, b] : {std::pair{48000.0, 44100.0}, std::pair{44100.0, 48000.0}, std::pair{96000.0, 48000.0},
                      std::pair{48000.0, 88200.0}})
  {
    const Signal x = makeSine(a, 1000.0, 1.0, -6.0, 0.0);
    const Signal y = Resampler::resampleOffline(x, a, b);
    CHECK(y.size() == static_cast<std::size_t>(std::lround(x.size() * b / a)));
    // compare against an ideal sine at the new rate in the middle (no delay allowed)
    double err = 0, ref = 0;
    for (std::size_t i = y.size() / 4; i < 3 * y.size() / 4; ++i)
    {
      const double ideal = dbToGain(-6.0) * std::sin(2 * kPi * 1000.0 * i / b);
      err += (y[i] - ideal) * (y[i] - ideal);
      ref += ideal * ideal;
    }
    CHECK(10 * std::log10(err / ref) < -80.0); // better than -80 dB error
  }
}

TEST(resampler_rejects_aliases)
{
  // 30 kHz at 96k -> 48k must be removed (would alias to 18 kHz)
  const Signal x = makeSine(96000, 30000.0, 0.5, 0.0, 0.0);
  const Signal y = Resampler::resampleOffline(x, 96000, 48000);
  Signal mid(y.begin() + 4000, y.end() - 4000);
  CHECK(gainToDb(rms(mid)) < -90.0);
}

TEST(convolver_matches_direct_convolution)
{
  Signal ir = makePinkNoise(48000, 0.05, -10, 9);
  for (std::size_t i = 0; i < ir.size(); ++i)
    ir[i] *= static_cast<float>(std::exp(-double(i) / 400.0));
  const Signal x = makePinkNoise(48000, 0.2, -12, 4);
  const auto ref = fftConvolve(std::vector<double>(x.begin(), x.end()), std::vector<double>(ir.begin(), ir.end()));
  Convolver c;
  c.load(ir, 64);
  Signal y(x.size());
  // irregular host block sizes
  std::size_t pos = 0;
  int sizes[] = {17, 64, 128, 3, 200, 511};
  int k = 0;
  while (pos < x.size())
  {
    const int n = static_cast<int>(std::min<std::size_t>(sizes[k++ % 6], x.size() - pos));
    c.process(x.data() + pos, y.data() + pos, n);
    pos += n;
  }
  const int L = c.latency();
  for (std::size_t i = static_cast<std::size_t>(L); i < x.size(); i += 13)
    CHECK_NEAR(y[i], ref[i - L], 1e-4);
}

// ---------------------------------------------------------------- analysis
TEST(analysis_linear_filter_response)
{
  ReferenceAmpSettings s;
  s.linear = true;
  s.midBoostDb = 6.0;
  s.postGainDb = -3.0;
  auto amp = makeReferenceAmp(s);
  SystemFn fn = [&](const Signal& x) { return renderOffline(*amp, x, 48000).output; };
  const auto c = measureResponse(fn, 48000, -20.0, 3.0);
  // expected: -3 dB broadband, +6 dB at 800 Hz
  Biquad pk = Biquad::peaking(48000, 800, 6.0, 0.8);
  for (std::size_t i = 0; i < c.freqs.size(); ++i)
  {
    const double expected = -3.0 + gainToDb(pk.magnitudeAt(48000, c.freqs[i]));
    CHECK_NEAR(c.db[i], expected, 0.35); // band averaging over 1/6 octave
  }
}

TEST(analysis_harmonics_symmetric_vs_asymmetric)
{
  ReferenceAmpSettings sym;
  sym.preGainDb = 18;
  ReferenceAmpSettings asym = sym;
  asym.bias = 0.4;
  auto a = makeReferenceAmp(sym), b = makeReferenceAmp(asym);
  const Signal x = makeSine(48000, 440, 1.5, -12.0, 10.0);
  const Signal oa = renderOffline(*a, x, 48000).output;
  const Signal steadyA(oa.begin() + 24000, oa.end() - 2000);
  const Signal ob = renderOffline(*b, x, 48000).output;
  const Signal steadyB(ob.begin() + 24000, ob.end() - 2000);
  const auto ha = measureHarmonics(steadyA, 48000, 440, -12);
  const auto hb = measureHarmonics(steadyB, 48000, 440, -12);
  CHECK(ha.thdPercent > 5.0);            // driven tanh distorts
  CHECK(ha.harmonicsDbc[0] < -60.0);     // symmetric: no H2
  CHECK(ha.harmonicsDbc[1] > -30.0);     // strong H3
  CHECK(hb.harmonicsDbc[0] > -40.0);     // bias produces H2
  CHECK(hb.evenOddRatioDb > ha.evenOddRatioDb + 30.0);
}

TEST(analysis_harmonic_amplitude_is_calibrated)
{
  const Signal x = makeSine(48000, 1000, 1.0, -10.0, 0.0);
  const auto h = measureHarmonics(x, 48000, 1000, -10);
  CHECK_NEAR(h.outputFundamentalDbfs, -10.0, 0.05);
  CHECK(h.thdPercent < 0.01);
}

TEST(analysis_full_report_tracks_compression)
{
  ReferenceAmpSettings clean;
  clean.linear = true;
  ReferenceAmpSettings dirty;
  dirty.preGainDb = 24;
  auto a = makeReferenceAmp(clean), b = makeReferenceAmp(dirty);
  AnalysisOptions opt;
  opt.sweepSeconds = 2.0;
  const auto ra = analyseProcessor(*a, opt);
  const auto rb = analyseProcessor(*b, opt);
  CHECK_NEAR(ra.compressionDb, 0.0, 0.2);
  CHECK(rb.compressionDb > 15.0);
  CHECK(rb.kneeInputDbfs < -15.0);
  CHECK(ra.noiseFloorDbfs < -150);
  const auto d = diffAnalyses(ra, rb);
  CHECK(d.compressionDiffDb > 15.0);
}

// ---------------------------------------------------------------- comparison / refinement
TEST(compare_identical_is_perfect_even_with_latency_and_gain)
{
  const auto prog = makeSyntheticGuitarProgramme(48000);
  ReferenceAmpSettings s;
  s.preGainDb = 12;
  auto amp = makeReferenceAmp(s);
  const Signal a = renderOffline(*amp, prog.signal, 48000).output;
  Signal b(a.size() + 1234, 0.0f);
  for (std::size_t i = 0; i < a.size(); ++i)
    b[i + 1234] = a[i] * 0.5f; // -6 dB, delayed
  CompareOptions opt;
  const auto r = compareRenders(a, b, opt, prog.segments);
  CHECK(r.latencySamples == 1234);
  CHECK_NEAR(r.loudnessDiffDb, -6.02, 0.05);
  CHECK(r.overall.esr < 1e-6);
  CHECK(r.overall.bandMeanAbsDb < 0.05);
  CHECK(r.overall.envelopeCorr > 0.999);
  CHECK(r.segments.size() == prog.segments.size());
}

TEST(compare_detects_tone_difference_and_eq_solver_corrects_it)
{
  const auto prog = makeSyntheticGuitarProgramme(48000);
  ReferenceAmpSettings s;
  s.preGainDb = 12;
  auto a = makeReferenceAmp(s);
  ReferenceAmpSettings k = s;
  k.midBoostDb = 4.0; // "Kemper" with a mid hump
  auto b = makeReferenceAmp(k);
  const Signal ya = renderOffline(*a, prog.signal, 48000).output;
  const Signal yb = renderOffline(*b, prog.signal, 48000).output;
  const auto r = compareRenders(ya, yb, CompareOptions{});
  CHECK(r.overall.bandMeanAbsDb > 0.5);
  const auto plan = planRefinement(r);
  CHECK(!plan.converged);
  CHECK(plan.eq.residualMeanAbsDb < plan.eq.initialMeanAbsDb * 0.6);
  // the 640 Hz band (index 3) should be cut
  CHECK(plan.eq.gainsDb[3] < -1.0);
}

TEST(eq_solver_recovers_known_curve)
{
  const auto bands = kemperGraphicEqBands();
  const std::vector<double> truth = {2, -1, 0, 3, -2, 1.5, -3, 2};
  std::vector<double> freqs, diff;
  for (const auto& b : octaveBands(40, 16000, 3))
  {
    double db = 0;
    for (std::size_t j = 0; j < bands.size(); ++j)
      db += gainToDb(Biquad::peaking(48000, bands[j].freqHz, truth[j], bands[j].q).magnitudeAt(48000, b.centre));
    freqs.push_back(b.centre);
    diff.push_back(-db); // measured difference that the EQ must cancel
  }
  const auto sol = solveCorrectiveEq(freqs, diff, bands);
  for (std::size_t j = 0; j < bands.size(); ++j)
    CHECK_NEAR(sol.gainsDb[j], truth[j], 0.25);
  CHECK(sol.residualMeanAbsDb < 0.1);
}

TEST(refinement_stall_detection)
{
  std::vector<RefinementIteration> h{{0, 2.0, 0.9, {}}, {1, 1.2, 0.95, {}}};
  CHECK(!refinementStalled(h));
  h.push_back({2, 1.15, 0.95, {}});
  CHECK(refinementStalled(h));
}

// ---------------------------------------------------------------- calibration / workflow
TEST(calibration_gain_structure)
{
  InterfaceCalibration iface;
  iface.inputDbuAt0dBFS = 18.0;
  const auto g = computeBridgeGains(iface, 12.0, -2.0, -6.0);
  CHECK_NEAR(g.inputGainDb, 6.0, 1e-9); // 18 dBu interface, 12 dBu model -> +6 dB
  CHECK_NEAR(g.outputGainDb, -4.0, 1e-9);
  CHECK(g.modelCalibrated);
  const auto u = computeBridgeGains(iface, std::nullopt, -2.0);
  CHECK(!u.modelCalibrated);
  CHECK_NEAR(u.inputGainDb, 0.0, 1e-9);
}

TEST(loopback_measurement)
{
  const Signal played = makeClickTrain(48000, 4, 0.25, -12.0);
  Signal rec(played.size() + 600, 0.0f);
  for (std::size_t i = 0; i < played.size(); ++i)
    rec[i + 517] = played[i] * 0.7f;
  const auto r = analyseLoopback(played, rec, 48000);
  CHECK(r.ok);
  CHECK(r.latencySamples == 517);
  CHECK_NEAR(r.gainDb, gainToDb(0.7), 0.2);
}

TEST(workflow_checks)
{
  BridgeSnapshot s;
  CHECK(!allPassed(preflightChecks(s)));
  s.modelLoaded = s.audioRunning = true;
  s.deviceRate = s.modelRate = 48000;
  s.bufferSize = 128;
  s.modelCalibrated = true;
  s.loopbackMeasured = true;
  s.cabinet = CabinetMode::IncludedInCapture;
  s.outPeakDb = -8;
  CHECK(allPassed(preflightChecks(s), false));
  s.outClips = 3;
  CHECK(!allPassed(preflightChecks(s)));
  CHECK(profilingSteps().size() == 9);
}

// ---------------------------------------------------------------- real NAM models
TEST(nam_inspect_example_models)
{
  const auto w = inspectNamFile(data("wavenet.nam"));
  CHECK(w.architecture == "WaveNet");
  CHECK(w.weightCount == 131);
  CHECK(w.sampleRateRecorded && w.sampleRate == 48000);
  CHECK(w.gearMake == "Darkglass Electronics");
  CHECK(w.loudness.has_value());
  CHECK(w.receptiveFieldSamples > 1);
  const auto l = inspectNamFile(data("lstm.nam"));
  CHECK(l.architecture == "LSTM");
  CHECK(l.lstmHidden > 0);
  const auto s = inspectNamFile(data("wavenet_a1_standard.nam"));
  CHECK(!s.sampleRateRecorded);
  CHECK(s.weightCount == 13802);
  CHECK(!s.warnings.empty());
}

TEST(nam_rejects_non_models)
{
  const auto p = (tmpDir() / "bogus.nam").string();
  std::ofstream(p) << "{\"hello\": 1}";
  bool threw = false;
  try
  {
    inspectNamFile(p);
  }
  catch (const std::exception&)
  {
    threw = true;
  }
  CHECK(threw);
}

TEST(nam_inference_runs_and_is_deterministic)
{
  for (const char* f : {"wavenet.nam", "lstm.nam", "wavenet_a1_standard.nam"})
  {
    NamAmp a(data(f)), b(data(f));
    const auto prog = makeSyntheticGuitarProgramme(48000);
    const Signal ya = renderOffline(a, prog.signal, 48000, 512).output;
    const Signal yb = renderOffline(b, prog.signal, 48000, 97).output; // different block size
    CHECK(ya.size() == prog.signal.size());
    double maxDiff = 0;
    bool finite = true;
    for (std::size_t i = 0; i < ya.size(); ++i)
    {
      finite = finite && std::isfinite(ya[i]);
      maxDiff = std::max(maxDiff, static_cast<double>(std::fabs(ya[i] - yb[i])));
    }
    CHECK(finite);
    CHECK(rms(ya) > 1e-5);    // produces output
    CHECK(maxDiff < 1e-4);    // block size must not change the result
  }
}

TEST(nam_render_at_other_rates_uses_resampler)
{
  NamAmp a(data("wavenet_a1_standard.nam"));
  const Signal x = makeSine(44100, 220, 1.0, -18.0);
  const auto r = renderOffline(a, x, 44100);
  CHECK(r.resampled);
  CHECK(r.processedAtRate == 48000);
  CHECK(r.output.size() == x.size());
}

TEST(nam_full_analysis_runs)
{
  NamAmp a(data("wavenet_a1_standard.nam"));
  AnalysisOptions opt;
  opt.sweepSeconds = 2.0;
  const auto r = analyseProcessor(a, opt);
  CHECK(r.response.size() == 3);
  CHECK(!r.gainCurve.empty());
  for (const auto& c : r.response)
    for (double v : c.db)
      CHECK(std::isfinite(v));
  const auto js = analysisToJson(r);
  CHECK(js.find("compression_db") != std::string::npos);
}

TEST(bridge_engine_matches_offline_render)
{
  // The real-time path must produce exactly what offline rendering produces.
  auto amp = std::make_unique<NamAmp>(data("wavenet.nam"));
  NamAmp ref(data("wavenet.nam"));
  const auto prog = makeSyntheticGuitarProgramme(48000);
  Signal x(prog.signal.begin(), prog.signal.begin() + 48000 * 3);
  const Signal expected = renderOffline(ref, x, 48000, 256).output;

  BridgeEngine e;
  e.setModel(std::move(amp));
  e.prepare(48000, 256);
  e.setInputGainDb(0);
  e.setOutputGainDb(0);
  Signal y(x.size());
  for (std::size_t pos = 0; pos < x.size(); pos += 256)
  {
    const int n = static_cast<int>(std::min<std::size_t>(256, x.size() - pos));
    e.process(x.data() + pos, y.data() + pos, n);
  }
  CHECK(e.latencySamples() == 0);
  CHECK(!e.resampling());
  for (std::size_t i = 0; i < x.size(); i += 7)
    CHECK_NEAR(y[i], expected[i], 1e-5);
  CHECK(e.meters().activeSeconds.load() > 2.0);
}

TEST(bridge_engine_resampling_path_is_stable)
{
  BridgeEngine e;
  e.setModel(std::make_unique<NamAmp>(data("wavenet.nam")));
  e.prepare(44100, 128); // model is 48 kHz
  CHECK(e.resampling());
  const Signal x = makeSine(44100, 220, 2.0, -18);
  Signal y(x.size());
  for (std::size_t pos = 0; pos < x.size(); pos += 128)
  {
    const int n = static_cast<int>(std::min<std::size_t>(128, x.size() - pos));
    e.process(x.data() + pos, y.data() + pos, n);
  }
  CHECK(e.meters().underruns.load() == 0);
  // after the fixed latency, output must be a steady periodic signal at 220 Hz
  Signal tail(y.end() - 22050, y.end());
  const auto h = measureHarmonics(tail, 44100, 220, -18);
  CHECK(h.outputFundamentalDbfs > -80);
}

TEST(bridge_modes_and_clip_counting)
{
  BridgeEngine e;
  e.prepare(48000, 64);
  Signal in(64, 1.0f), out(64);
  e.setMode(BridgeEngine::Mode::Bypass);
  e.process(in.data(), out.data(), 64);
  CHECK(out[10] == 1.0f);
  CHECK(e.meters().inClips.load() == 64);
  e.setMode(BridgeEngine::Mode::TestTone);
  e.process(in.data(), out.data(), 64);
  CHECK(peakAbs(out) < 0.13);
  e.setMode(BridgeEngine::Mode::Mute);
  e.process(in.data(), out.data(), 64);
  CHECK(peakAbs(out) == 0.0);
}

// ---------------------------------------------------------------- projects
TEST(project_import_preserves_original_and_roundtrips)
{
  const auto root = tmpDir() / "library";
  fs::remove_all(root);
  ProfileLibrary lib(root.string());
  const std::string original = data("wavenet.nam");
  const std::string before = sha256File(original);
  auto p = lib.importNam(original);
  CHECK(sha256File(original) == before); // original untouched
  CHECK(p.namSha256 == before);
  CHECK(fs::exists(p.namCopyPath));
  std::string msg;
  CHECK(lib.verifyIntegrity(p, &msg));

  p.notes = "tested";
  p.cabinet = CabinetMode::BridgeIr;
  p.verifications.push_back({"t", "di.wav", "kemper.wav", 0.8, 2.1, 0.97, 0.1, 123, "ok", "r.html", {1, 2}});
  lib.save(p);
  const auto q = lib.load(p.id);
  CHECK(q.notes == "tested");
  CHECK(q.cabinet == CabinetMode::BridgeIr);
  CHECK(q.verifications.size() == 1 && q.verifications[0].latencySamples == 123);
  CHECK(q.info.architecture == "WaveNet");
  CHECK(lib.list().size() == 1);

  // Kemper rig registration accepts only Rig Manager exports
  const auto bad = (tmpDir() / "fake.txt").string();
  std::ofstream(bad) << "x";
  bool threw = false;
  try
  {
    lib.registerKemperRig(p, bad, "");
  }
  catch (const std::exception&)
  {
    threw = true;
  }
  CHECK(threw);
  const auto rig = (tmpDir() / "My Rig.krig").string();
  std::ofstream(rig, std::ios::binary) << "exported-by-rig-manager";
  lib.registerKemperRig(p, rig, "");
  CHECK(lib.load(p.id).stage == ProjectStage::Exported);

  lib.remove(p.id);
  CHECK(lib.list().empty());
  CHECK(fs::exists(original)); // removing a project never touches the original
}

TEST(batch_import_reports_errors_without_stopping)
{
  const auto root = tmpDir() / "library2";
  fs::remove_all(root);
  ProfileLibrary lib(root.string());
  const auto bogus = (tmpDir() / "bogus2.nam").string();
  std::ofstream(bogus) << "not json";
  std::vector<std::string> errs;
  const auto ps = lib.importBatch({data("wavenet.nam"), bogus, data("lstm.nam")}, &errs);
  CHECK(ps.size() == 2);
  CHECK(errs.size() == 1);
}

TEST(html_report_generation)
{
  const auto prog = makeSyntheticGuitarProgramme(48000);
  NamAmp a(data("wavenet.nam"));
  const Signal ya = renderOffline(a, prog.signal, 48000).output;
  const auto cmp = compareRenders(ya, ya, CompareOptions{}, prog.segments);
  const auto plan = planRefinement(cmp);
  CHECK(plan.converged);
  const auto info = inspectNamFile(data("wavenet.nam"));
  VerificationReportInput in;
  in.title = "Test";
  in.model = &info;
  in.comparison = &cmp;
  in.plan = &plan;
  in.syntheticDi = true;
  const auto html = verificationReportHtml(in);
  CHECK(html.find("<svg") != std::string::npos);
  CHECK(html.find("synthetic DI") != std::string::npos);
}

int main(int argc, char** argv)
{
  const std::string filter = argc > 1 ? argv[1] : "";
  int failed = 0, run = 0;
  for (const auto& t : npbtest::registry())
  {
    if (!filter.empty() && t.name.find(filter) == std::string::npos)
      continue;
    ++run;
    try
    {
      t.fn();
      std::cout << "[ OK ] " << t.name << "\n";
    }
    catch (const npbtest::Failure& f)
    {
      ++failed;
      std::cout << "[FAIL] " << t.name << "\n       " << f.msg << "\n";
    }
    catch (const std::exception& e)
    {
      ++failed;
      std::cout << "[FAIL] " << t.name << "\n       exception: " << e.what() << "\n";
    }
  }
  std::cout << "\n" << run - failed << "/" << run << " tests passed, " << npbtest::checks() << " checks\n";
  return failed ? 1 : 0;
}
