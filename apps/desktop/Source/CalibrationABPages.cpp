#include "Pages.h"

#include "npb/AudioFile.h"
#include "npb/Calibration.h"
#include "npb/Loudness.h"
#include "npb/NamModel.h"
#include "npb/Report.h"
#include "npb/Resampler.h"

using namespace ui;

// ================================================================= CalibrationPage
CalibrationPage::CalibrationPage(AppState& s)
: Page("Audio Calibration", "Interface, routing, analog levels and loop-back latency.")
, mS(s)
{
  mSelector = std::make_unique<juce::AudioDeviceSelectorComponent>(mS.audio().deviceManager(), 1, 8, 1, 8, false, false,
                                                                   false, false);
  mResult = makeReadout();
  for (juce::Component* c : std::initializer_list<juce::Component*>{
         mSelector.get(), &mIn, &mOut, &mInL, &mOutL, &mIfaceIn, &mIfaceOut, &mIfaceInL, &mIfaceOutL, &mLoop, &mGains,
         mResult.get()})
    addAndMakeVisible(c);
  styleButton(mGains, true);
  for (auto* e : {&mIfaceIn, &mIfaceOut})
    e->setInputRestrictions(7, "-0123456789.");
  auto applyIface = [this] {
    if (!mS.hasProject())
      return;
    mS.project().interface.inputDbuAt0dBFS = mIfaceIn.getText().getDoubleValue();
    mS.project().interface.outputDbuAt0dBFS = mIfaceOut.getText().getDoubleValue();
    mS.saveProject();
  };
  mIfaceIn.onFocusLost = mIfaceIn.onReturnKey = applyIface;
  mIfaceOut.onFocusLost = mIfaceOut.onReturnKey = applyIface;
  auto applyRouting = [this] {
    mS.audio().setRouting(mIn.getSelectedId() - 1, mOut.getSelectedId() - 1, false);
    mS.settings().setValue("inputChannel", mIn.getSelectedId() - 1);
    mS.settings().setValue("outputChannel", mOut.getSelectedId() - 1);
  };
  mIn.onChange = applyRouting;
  mOut.onChange = applyRouting;
  mLoop.onClick = [this] { runLoopback(); };
  mGains.onClick = [this] { computeGains(); };
  mS.audio().deviceManager().addChangeListener(this);
  refreshChannels();
}

CalibrationPage::~CalibrationPage() { mS.audio().deviceManager().removeChangeListener(this); }

void CalibrationPage::changeListenerCallback(juce::ChangeBroadcaster*) { refreshChannels(); }

void CalibrationPage::pageShown()
{
  refreshChannels();
  if (mS.hasProject())
  {
    mIfaceIn.setText(juce::String(mS.project().interface.inputDbuAt0dBFS, 1), false);
    mIfaceOut.setText(juce::String(mS.project().interface.outputDbuAt0dBFS, 1), false);
  }
}

void CalibrationPage::refreshChannels()
{
  mIn.clear(juce::dontSendNotification);
  mOut.clear(juce::dontSendNotification);
  if (auto* d = mS.audio().deviceManager().getCurrentAudioDevice())
  {
    const auto ins = d->getInputChannelNames(), outs = d->getOutputChannelNames();
    for (int i = 0; i < ins.size(); ++i)
      mIn.addItem(juce::String(i + 1) + ": " + ins[i], i + 1);
    for (int i = 0; i < outs.size(); ++i)
      mOut.addItem(juce::String(i + 1) + ": " + outs[i], i + 1);
  }
  mIn.setSelectedId(mS.audio().inputChannel() + 1, juce::dontSendNotification);
  mOut.setSelectedId(mS.audio().outputChannel() + 1, juce::dontSendNotification);
}

void CalibrationPage::resized()
{
  auto r = content();
  auto left = r.removeFromLeft(r.getWidth() / 2);
  mSelector->setBounds(left);
  r.removeFromLeft(16);
  auto row = [&](juce::Label& l, juce::Component& c) {
    auto a = r.removeFromTop(28);
    l.setBounds(a.removeFromLeft(260));
    c.setBounds(a.reduced(0, 2));
    r.removeFromTop(4);
  };
  row(mInL, mIn);
  row(mOutL, mOut);
  row(mIfaceInL, mIfaceIn);
  row(mIfaceOutL, mIfaceOut);
  auto b = r.removeFromTop(32);
  mLoop.setBounds(b.removeFromLeft(180).reduced(2));
  mGains.setBounds(b.removeFromLeft(200).reduced(2));
  r.removeFromTop(8);
  mResult->setBounds(r);
}

void CalibrationPage::runLoopback()
{
  const double fs = mS.audio().sampleRate();
  if (fs <= 0)
  {
    mResult->setText("Start an audio device first.", false);
    return;
  }
  mResult->setText("Patch the selected interface output to the selected input, then wait ~5 s...\n", false);
  auto played = std::make_shared<npb::Signal>(npb::makeClickTrain(fs, 8, 0.5, -12.0));
  mS.audio().startRecording(*played, 0.6, [this, played, fs](npb::Signal rec) {
    const auto r = npb::analyseLoopback(*played, rec, fs);
    mResult->setText(r.message, false);
    if (r.ok)
    {
      mS.loopbackMeasured = true;
      mS.loopbackLatency = r.latencySamples;
    }
    if (mS.audio().bridge().hasModel())
      mS.audio().startBridge();
  });
}

void CalibrationPage::computeGains()
{
  if (!mS.hasProject())
  {
    mResult->setText("Open a project first.", false);
    return;
  }
  auto& p = mS.project();
  p.interface.inputDbuAt0dBFS = mIfaceIn.getText().getDoubleValue();
  p.interface.outputDbuAt0dBFS = mIfaceOut.getText().getDoubleValue();
  const auto iface = p.interface;
  const auto namIn = mS.effectiveInputLevelDbu();
  const std::string path = p.namCopyPath;
  auto gains = std::make_shared<npb::BridgeGains>();
  mS.runJob("Measuring model headroom",
            [=] {
              // Worst case: the hottest realistic input (0 dBFS at the interface after input gain)
              // through the model — loud sweep plus hard picking.
              npb::NamAmp amp(path);
              const double inGainDb = namIn ? iface.inputDbuAt0dBFS - *namIn : 0.0;
              amp.setInputGainDb(inGainDb);
              const double fs = amp.nativeSampleRate();
              auto sweep = npb::makeLogSweep(fs, 20, 20000, 3.0, 0.0).signal;
              auto prog = npb::makeSyntheticGuitarProgramme(fs);
              for (auto& v : prog.signal)
                v *= 2.0f; // synthetic peaks at -6 dBFS -> 0 dBFS
              sweep.insert(sweep.end(), prog.signal.begin(), prog.signal.end());
              const auto y = npb::renderOffline(amp, sweep, fs).output;
              *gains = npb::computeBridgeGains(iface, namIn, npb::gainToDb(npb::peakAbs(y)), -6.0);
            },
            [this, gains] {
              auto& pr = mS.project();
              pr.inputGainDb = gains->inputGainDb;
              pr.outputGainDb = gains->outputGainDb;
              pr.stage = std::max(pr.stage, npb::ProjectStage::Calibrated);
              mS.saveProject();
              mS.audio().bridge().setInputGainDb(static_cast<float>(gains->inputGainDb));
              mS.audio().bridge().setOutputGainDb(static_cast<float>(gains->outputGainDb));
              juce::String t;
              for (const auto& n : gains->notes)
                t << n << "\n";
              t << "\nApplied to the project and the bridge.";
              mResult->setText(t, false);
            });
}

// ================================================================= ABPage
namespace
{
// Play x through the hardware loop (interface out -> Kemper -> interface in) and return the
// latency-aligned recording at the same rate. Blocks the calling (worker) thread.
npb::Signal hardwareLoop(AudioEngine& audio, const npb::Signal& x, double fs)
{
  const double dev = audio.sampleRate();
  if (dev <= 0)
    throw std::runtime_error("No audio device running");
  // Shared state: if the wait times out, the pending callbacks still own valid memory.
  struct Shared
  {
    npb::Signal out, rec;
    juce::WaitableEvent done;
  };
  auto sh = std::make_shared<Shared>();
  sh->out = npb::Resampler::resampleOffline(x, fs, dev);
  juce::MessageManager::callAsync([&audio, sh] {
    audio.startRecording(sh->out, 0.5, [sh](npb::Signal r) {
      sh->rec = std::move(r);
      sh->done.signal();
    });
  });
  if (!sh->done.wait(static_cast<int>(1000.0 * (x.size() / fs + 10.0))))
    throw std::runtime_error("Re-amp recording timed out");
  npb::Signal y = npb::Resampler::resampleOffline(sh->rec, dev, fs);
  const long lag = npb::bestLag(x, y, static_cast<long>(0.3 * fs));
  if (lag > 0)
    y.erase(y.begin(), y.begin() + lag);
  y.resize(x.size(), 0.0f);
  return y;
}
} // namespace

ABPage::ABPage(AppState& s)
: Page("A/B Sound Comparison",
       "Same DI through the original NAM model (A) and the Kemper Profile (B): aligned, loudness-matched, measured.")
, mS(s)
{
  mResults = makeReadout();
  for (juce::Component* c : std::initializer_list<juce::Component*>{
         &mDi, &mSynth, &mRender, &mLoadB, &mReamp, &mAnalyseB, &mCompare, &mPlay, &mToggle, &mSave, &mDiff,
         mResults.get(), &mDiLabel, &mBar})
    addAndMakeVisible(c);
  styleButton(mCompare, true);
  mDiff.setRange(40, 16000, -12, 12, true);
  mDiff.setLabels("Hz", "B - A dB");
  mDi.onClick = [this] { loadDi(); };
  mSynth.onClick = [this] {
    auto p = npb::makeSyntheticGuitarProgramme(48000);
    mS.di = p.signal;
    mS.diRate = p.fs;
    mS.diSegments = p.segments;
    mS.diSynthetic = true;
    mS.diName = "Built-in synthetic DI (24 s)";
    mS.renderA.clear();
    mS.renderB.clear();
    refresh();
  };
  mRender.onClick = [this] { renderNam(); };
  mLoadB.onClick = [this] { loadKemper(); };
  mReamp.onClick = [this] { reampKemper(); };
  mAnalyseB.onClick = [this] { analyseKemper(); };
  mCompare.onClick = [this] { compare(); };
  mPlay.onClick = [this] {
    if (mS.audio().playing())
      mS.audio().stop();
    else if (mS.comparison && !mS.renderA.empty() && !mS.renderB.empty())
    {
      // align and loudness-match B exactly as the measurement did
      const auto& c = *mS.comparison;
      npb::Signal b = mS.renderB;
      if (c.latencySamples > 0)
        b.erase(b.begin(), b.begin() + std::min<long>(c.latencySamples, (long)b.size()));
      const auto g = static_cast<float>(npb::dbToGain(c.gainAppliedToBDb));
      for (auto& v : b)
        v *= g;
      b.resize(mS.renderA.size(), 0.0f);
      mS.audio().setPlayerBuffers(mS.renderA, b, mS.diRate);
      mS.audio().play(true);
    }
  };
  mToggle.onClick = [this] { mS.audio().selectB(!mS.audio().isB()); };
  mSave.onClick = [this] { saveVerification(); };
  mS.addChangeListener(this);
  startTimerHz(15);
  refresh();
}

ABPage::~ABPage()
{
  stopTimer();
  mS.removeChangeListener(this);
}

void ABPage::resized()
{
  auto r = content();
  auto row1 = r.removeFromTop(32);
  for (auto* b : {&mDi, &mSynth, &mRender})
    b->setBounds(row1.removeFromLeft(150).reduced(2));
  row1.removeFromLeft(10);
  mDiLabel.setBounds(row1);
  auto row2 = r.removeFromTop(32);
  mLoadB.setBounds(row2.removeFromLeft(220).reduced(2));
  mReamp.setBounds(row2.removeFromLeft(210).reduced(2));
  mAnalyseB.setBounds(row2.removeFromLeft(200).reduced(2));
  mCompare.setBounds(row2.removeFromLeft(110).reduced(2));
  auto row3 = r.removeFromTop(32);
  mPlay.setBounds(row3.removeFromLeft(90).reduced(2));
  mToggle.setBounds(row3.removeFromLeft(90).reduced(2));
  mSave.setBounds(row3.removeFromLeft(160).reduced(2));
  row3.removeFromLeft(10);
  mBar.setBounds(row3.reduced(0, 6));
  r.removeFromTop(8);
  mDiff.setBounds(r.removeFromTop(r.getHeight() * 2 / 5));
  r.removeFromTop(8);
  mResults->setBounds(r);
}

void ABPage::timerCallback()
{
  mToggle.setButtonText(mS.audio().isB() ? "B: Kemper" : "A: NAM");
  mToggle.setToggleState(mS.audio().isB(), juce::dontSendNotification);
  mPlay.setButtonText(mS.audio().playing() ? "Stop" : "Play");
  mProgress = mS.audio().job() == AudioEngine::Job::Recorder ? mS.audio().recordProgress() : (mS.busy() ? -1.0 : 0.0);
}

void ABPage::refresh()
{
  mDiLabel.setText(mS.diName + "  (" + juce::String(mS.di.size() / mS.diRate, 1) + " s @ " + juce::String(mS.diRate, 0) +
                     " Hz)" + (mS.renderA.empty() ? "" : "  | A rendered") + (mS.renderB.empty() ? "" : "  | B recorded"),
                   juce::dontSendNotification);
  const bool p = mS.hasProject() && !mS.busy();
  mRender.setEnabled(p);
  mCompare.setEnabled(p && !mS.renderA.empty() && !mS.renderB.empty());
  mSave.setEnabled(p && mS.comparison.has_value());
  mPlay.setEnabled(mS.comparison.has_value());
  mAnalyseB.setEnabled(p && mS.namAnalysis.has_value());
  if (!mS.comparison)
  {
    mResults->setText(
      "Verification wiring (Profile stored on the Kemper, normal play mode):\n"
      "  interface output -> reamp box -> Kemper INPUT,   Kemper MAIN/DIRECT output -> interface input\n"
      "  or use Kemper USB audio re-amping (OS 9+) with the Kemper selected as the audio device.\n\n"
      "1. Render A from the DI.  2. Re-amp B (or load a recording of the same DI through the Kemper).\n"
      "3. Compare. Optionally 'Measure Kemper behaviour' runs the full analysis suite through the hardware.",
      false);
    mDiff.setSeries({});
    return;
  }
  const auto& c = *mS.comparison;
  juce::String t;
  t << c.verdict << "\n\n";
  t << juce::String("Segment").paddedRight(' ', 32) << "band mean  band max  env corr  env dB  trans dB  ESR\n";
  auto row = [&](const npb::SegmentMetrics& m) {
    t << juce::String(m.label).paddedRight(' ', 32) << fmt(m.bandMeanAbsDb, 2).paddedRight(' ', 11)
      << fmt(m.bandMaxAbsDb, 2).paddedRight(' ', 10) << fmt(m.envelopeCorr, 3).paddedRight(' ', 10)
      << fmt(m.envelopeMeanAbsDb, 2).paddedRight(' ', 8) << fmt(m.transientDiffDb, 2).paddedRight(' ', 10)
      << fmt(m.esr, 3) << "\n";
  };
  row(c.overall);
  for (const auto& sgm : c.segments)
    row(sgm);
  t << "\nLatency " << (int)c.latencySamples << " samples, loudness difference " << fmt(c.loudnessDiffDb, 2) << " dB\n";
  if (mS.plan)
  {
    t << "\nREFINEMENT PLAN\n" << mS.plan->summary << "\n";
    for (const auto& sg : mS.plan->suggestions)
      t << "  [" << sg.area << "] " << sg.parameter << ": " << sg.action << "\n";
  }
  if (!mS.iterations.empty())
  {
    t << "\nITERATIONS\n";
    for (const auto& it : mS.iterations)
      t << "  #" << it.index << "  band error " << fmt(it.bandMeanAbsDb, 2) << " dB, envelope corr "
        << fmt(it.envelopeCorr, 3) << "\n";
    if (npb::refinementStalled(mS.iterations))
      t << "  -> improvement has stalled; further EQ changes are unlikely to help.\n";
  }
  mResults->setText(t, false);
  mDiff.setSeries({{"Kemper - NAM", c.bandFreqs, c.bandDiffDb, colours::accentB},
                   {"0 dB", {40, 16000}, {0, 0}, colours::textDim}});
}

void ABPage::loadDi()
{
  mChooser = std::make_unique<juce::FileChooser>("DI recording (dry guitar)", juce::File(), "*.wav");
  mChooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                        [this](const juce::FileChooser& fc) {
                          const auto f = fc.getResult();
                          if (f == juce::File())
                            return;
                          try
                          {
                            const auto af = npb::readWav(f.getFullPathName().toStdString());
                            mS.di = af.mono();
                            mS.diRate = af.sampleRate;
                            mS.diSegments.clear();
                            mS.diSynthetic = false;
                            mS.diName = f.getFileName();
                            mS.renderA.clear();
                            mS.renderB.clear();
                            refresh();
                          }
                          catch (const std::exception& e)
                          {
                            mS.setStatus(e.what());
                          }
                        });
}

void ABPage::renderNam()
{
  const std::string path = mS.project().namCopyPath;
  const double inGain = mS.project().inputGainDb, outGain = mS.project().outputGainDb;
  const npb::Signal di = mS.di;
  const double fs = mS.diRate;
  auto out = std::make_shared<npb::Signal>();
  mS.runJob("Rendering NAM",
            [=] {
              // Same gain staging as the bridge used while the Kemper profiled it.
              npb::NamAmp amp(path);
              amp.setInputGainDb(inGain);
              amp.setOutputGainDb(outGain);
              *out = npb::renderOffline(amp, di, fs).output;
            },
            [this, out] {
              mS.renderA = std::move(*out);
              mS.setStatus("A rendered (peak " + fmt(npb::gainToDb(npb::peakAbs(mS.renderA))) + " dBFS)");
            });
}

void ABPage::loadKemper()
{
  mChooser = std::make_unique<juce::FileChooser>("Kemper recording of the same DI", juce::File(), "*.wav");
  mChooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                        [this](const juce::FileChooser& fc) {
                          const auto f = fc.getResult();
                          if (f == juce::File())
                            return;
                          try
                          {
                            const auto af = npb::readWav(f.getFullPathName().toStdString());
                            mS.renderB = npb::Resampler::resampleOffline(af.mono(), af.sampleRate, mS.diRate);
                            refresh();
                          }
                          catch (const std::exception& e)
                          {
                            mS.setStatus(e.what());
                          }
                        });
}

void ABPage::reampKemper()
{
  const npb::Signal di = mS.di;
  const double fs = mS.diRate;
  auto out = std::make_shared<npb::Signal>();
  // recording itself is asynchronous on the audio thread; the worker waits for it
  mS.runJob("Re-amping through Kemper", [this, di, fs, out] { *out = hardwareLoop(mS.audio(), di, fs); },
            [this, out] {
              mS.renderB = std::move(*out);
              mS.setStatus("B recorded from the Kemper");
              if (mS.audio().bridge().hasModel())
                mS.audio().startBridge();
            });
}

void ABPage::analyseKemper()
{
  auto result = std::make_shared<npb::AnalysisReport>();
  const double fs = mS.namAnalysis->sampleRate;
  mS.runJob("Measuring Kemper behaviour",
            [this, result, fs] {
              npb::AnalysisOptions opt;
              opt.fs = fs;
              npb::SystemFn fn = [this, fs](const npb::Signal& x) { return hardwareLoop(mS.audio(), x, fs); };
              *result = npb::analyseSystem(fn, opt, "Kemper PROFILER (re-amp)");
            },
            [this, result] {
              mS.kemperAnalysis = *result;
              juce::File(mS.project().folder).getChildFile("analysis_kemper.json").replaceWithText(npb::analysisToJson(*result));
              mS.setStatus("Kemper behaviour measured; run Compare to include it in the refinement plan.");
            });
}

void ABPage::compare()
{
  const npb::Signal a = mS.renderA, b = mS.renderB;
  const auto segs = mS.diSegments;
  const double fs = mS.diRate;
  auto cmp = std::make_shared<npb::ComparisonReport>();
  auto plan = std::make_shared<npb::RefinementPlan>();
  std::optional<npb::AnalysisDelta> delta;
  if (mS.namAnalysis && mS.kemperAnalysis)
    delta = npb::diffAnalyses(*mS.namAnalysis, *mS.kemperAnalysis);
  mS.runJob("Comparing",
            [=] {
              npb::CompareOptions o;
              o.fs = fs;
              *cmp = npb::compareRenders(a, b, o, segs);
              *plan = npb::planRefinement(*cmp, delta ? &*delta : nullptr);
            },
            [this, cmp, plan] {
              mS.comparison = *cmp;
              mS.plan = *plan;
              mS.iterations.push_back({static_cast<int>(mS.iterations.size()), cmp->overall.bandMeanAbsDb,
                                       cmp->overall.envelopeCorr, {}});
              refresh();
            });
}

void ABPage::saveVerification()
{
  auto& p = mS.project();
  const auto& c = *mS.comparison;
  const auto folder = juce::File(p.folder).getChildFile("verification");
  folder.createDirectory();
  const auto stamp = juce::Time::getCurrentTime().formatted("%Y%m%d-%H%M%S");
  const auto html = folder.getChildFile("report-" + stamp + ".html");
  npb::VerificationReportInput in;
  in.title = p.name + " — NAM vs Kemper verification";
  in.model = &p.info;
  in.comparison = &c;
  in.plan = mS.plan ? &*mS.plan : nullptr;
  in.analysisNam = mS.namAnalysis ? &*mS.namAnalysis : nullptr;
  in.analysisKemper = mS.kemperAnalysis ? &*mS.kemperAnalysis : nullptr;
  in.syntheticDi = mS.diSynthetic;
  html.replaceWithText(npb::verificationReportHtml(in));
  folder.getChildFile("comparison-" + stamp + ".json").replaceWithText(npb::comparisonToJson(c));
  const auto kem = folder.getChildFile("kemper-" + stamp + ".wav");
  npb::writeWavMono(kem.getFullPathName().toStdString(), mS.renderB, mS.diRate, npb::WavFormat::Float32);
  npb::VerificationRecord v;
  v.timestamp = npb::nowIso8601();
  v.diFile = mS.diName.toStdString();
  v.kemperRecording = kem.getFullPathName().toStdString();
  v.bandMeanAbsDb = c.overall.bandMeanAbsDb;
  v.bandMaxAbsDb = c.overall.bandMaxAbsDb;
  v.envelopeCorr = c.overall.envelopeCorr;
  v.esr = c.overall.esr;
  v.latencySamples = c.latencySamples;
  v.verdict = c.verdict;
  v.reportPath = html.getFullPathName().toStdString();
  p.verifications.push_back(v);
  p.stage = std::max(p.stage, npb::ProjectStage::Verified);
  mS.saveProject();
  mS.setStatus("Verification saved: " + html.getFileName());
}
