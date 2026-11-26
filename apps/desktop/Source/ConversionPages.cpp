#include "Pages.h"

#include "npb/Workflow.h"

using namespace ui;

// ================================================================= ConversionPage
struct ConversionPage::StepModel : public juce::ListBoxModel
{
  std::function<void(int)> onSelect;
  int getNumRows() override { return static_cast<int>(npb::profilingSteps().size()); }
  void paintListBoxItem(int row, juce::Graphics& g, int w, int h, bool selected) override
  {
    g.fillAll(selected ? colours::accent.withAlpha(0.25f) : colours::panel);
    g.setColour(selected ? colours::accent : colours::text);
    g.setFont(14.0f);
    g.drawText(npb::profilingSteps()[static_cast<std::size_t>(row)].title, 10, 0, w - 12, h, juce::Justification::centredLeft);
  }
  void selectedRowsChanged(int row) override
  {
    if (onSelect && row >= 0)
      onSelect(row);
  }
};

ConversionPage::ConversionPage(AppState& s)
: Page("Conversion Engine",
       "The NAM model runs live as the reference amp; the Kemper PROFILER creates the genuine Profile from it.")
, mS(s)
{
  mStepModel = std::make_unique<StepModel>();
  mStepModel->onSelect = [this](int r) {
    mStep = r;
    updateStep();
  };
  mSteps.setModel(mStepModel.get());
  mSteps.setRowHeight(30);
  mInstructions = makeReadout();
  for (juce::Component* c : std::initializer_list<juce::Component*>{
         &mSteps, mInstructions.get(), &mLoad, &mModel, &mBypass, &mTone, &mMute, &mReset, &mProfiled, &mRefined, &mInGain,
         &mOutGain, &mInLabel, &mOutLabel, &mState, &mInMeter, &mOutMeter, &mChecks})
    addAndMakeVisible(c);
  styleButton(mLoad, true);
  for (auto* sl : {&mInGain, &mOutGain})
  {
    sl->setSliderStyle(juce::Slider::LinearHorizontal);
    sl->setTextBoxStyle(juce::Slider::TextBoxRight, false, 64, 22);
    sl->setRange(-36.0, 36.0, 0.1);
  }
  mInGain.onValueChange = [this] {
    mS.audio().bridge().setInputGainDb(static_cast<float>(mInGain.getValue()));
    if (mS.hasProject())
      mS.project().inputGainDb = mInGain.getValue();
  };
  mOutGain.onValueChange = [this] {
    mS.audio().bridge().setOutputGainDb(static_cast<float>(mOutGain.getValue()));
    if (mS.hasProject())
      mS.project().outputGainDb = mOutGain.getValue();
  };
  mInGain.onDragEnd = mOutGain.onDragEnd = [this] { mS.saveProject(); };

  mLoad.onClick = [this] {
    const auto err = mS.loadBridge();
    mS.setStatus(err.isEmpty() ? "Bridge running: " + mS.project().name : "Bridge: " + err);
  };
  using M = npb::BridgeEngine::Mode;
  mModel.onClick = [this] { mS.audio().bridge().setMode(M::Model); };
  mBypass.onClick = [this] { mS.audio().bridge().setMode(M::Bypass); };
  mTone.onClick = [this] { mS.audio().bridge().setMode(M::TestTone); };
  mMute.onClick = [this] { mS.audio().bridge().setMode(M::Mute); };
  mReset.onClick = [this] {
    mS.audio().bridge().meters().resetCounters();
    mInMeter.resetClip();
    mOutMeter.resetClip();
  };
  mProfiled.onClick = [this] {
    if (!mS.hasProject())
      return;
    const auto post = npb::postProfilingChecks(snapshot());
    mChecks.setChecks(post);
    if (npb::allPassed(post, false))
    {
      mS.project().stage = std::max(mS.project().stage, npb::ProjectStage::Profiled);
      mS.saveProject();
      mS.setStatus("Profiling recorded as clean. Continue with Refine.");
    }
    else
      mS.setStatus("Profiling run had problems (see checks). Re-profile before continuing.");
  };
  mRefined.onClick = [this] {
    if (!mS.hasProject())
      return;
    mS.project().stage = std::max(mS.project().stage, npb::ProjectStage::Refined);
    mS.saveProject();
    mS.setStatus("Refine recorded. Verify on the A/B Sound Comparison page.");
  };
  mS.addChangeListener(this);
  mSteps.selectRow(0);
  startTimerHz(20);
}

ConversionPage::~ConversionPage()
{
  stopTimer();
  mS.removeChangeListener(this);
}

void ConversionPage::pageShown()
{
  if (mS.hasProject())
  {
    mInGain.setValue(mS.project().inputGainDb, juce::dontSendNotification);
    mOutGain.setValue(mS.project().outputGainDb, juce::dontSendNotification);
  }
  updateStep();
}

void ConversionPage::resized()
{
  auto r = content();
  auto left = r.removeFromLeft(300);
  mSteps.setBounds(left.removeFromTop(9 * 30 + 2));
  left.removeFromTop(8);
  mInstructions->setBounds(left);
  r.removeFromLeft(14);

  auto row = r.removeFromTop(32);
  mLoad.setBounds(row.removeFromLeft(200).reduced(0, 2));
  row.removeFromLeft(14);
  for (auto* b : {&mModel, &mBypass, &mTone, &mMute})
  {
    b->setBounds(row.removeFromLeft(90).reduced(2));
  }
  row.removeFromLeft(10);
  mState.setBounds(row);
  r.removeFromTop(10);
  auto g1 = r.removeFromTop(28);
  mInLabel.setBounds(g1.removeFromLeft(110));
  mInGain.setBounds(g1.removeFromLeft(300));
  g1.removeFromLeft(10);
  mInMeter.setBounds(g1.reduced(0, 4));
  auto g2 = r.removeFromTop(28);
  mOutLabel.setBounds(g2.removeFromLeft(110));
  mOutGain.setBounds(g2.removeFromLeft(300));
  g2.removeFromLeft(10);
  mOutMeter.setBounds(g2.reduced(0, 4));
  r.removeFromTop(12);
  auto row2 = r.removeFromTop(32);
  mReset.setBounds(row2.removeFromLeft(140).reduced(2));
  mProfiled.setBounds(row2.removeFromLeft(220).reduced(2));
  mRefined.setBounds(row2.removeFromLeft(140).reduced(2));
  r.removeFromTop(10);
  mChecks.setBounds(r);
}

npb::BridgeSnapshot ConversionPage::snapshot()
{
  auto& b = mS.audio().bridge();
  auto& m = b.meters();
  npb::BridgeSnapshot s;
  s.modelLoaded = b.hasModel();
  s.audioRunning = mS.audio().running() && mS.audio().job() == AudioEngine::Job::Bridge;
  s.deviceRate = mS.audio().sampleRate();
  s.modelRate = mS.hasProject() ? mS.project().info.sampleRate : 0;
  s.bufferSize = mS.audio().bufferSize();
  s.resampling = b.resampling();
  s.inPeakDb = m.inPeakDb.load();
  s.outPeakDb = m.outPeakDb.load();
  s.inClips = m.inClips.load();
  s.outClips = m.outClips.load();
  s.signalPresent = m.signalPresent.load();
  s.activeSeconds = m.activeSeconds.load();
  s.underruns = m.underruns.load();
  s.loopbackMeasured = mS.loopbackMeasured;
  s.loopbackLatency = mS.loopbackLatency;
  s.modelCalibrated = mS.effectiveInputLevelDbu().has_value();
  if (mS.hasProject())
  {
    s.cabinet = mS.project().cabinet;
    s.cabIrLoaded = !mS.project().cabIrPath.empty();
  }
  return s;
}

void ConversionPage::timerCallback()
{
  auto& m = mS.audio().bridge().meters();
  mInMeter.setLevel(m.inPeakDb.load(), m.inRmsDb.load(), m.inClips.load() > 0);
  mOutMeter.setLevel(m.outPeakDb.load(), m.outRmsDb.load(), m.outClips.load() > 0);
  using M = npb::BridgeEngine::Mode;
  const auto mode = mS.audio().bridge().mode();
  mModel.setToggleState(mode == M::Model, juce::dontSendNotification);
  mBypass.setToggleState(mode == M::Bypass, juce::dontSendNotification);
  mTone.setToggleState(mode == M::TestTone, juce::dontSendNotification);
  mMute.setToggleState(mode == M::Mute, juce::dontSendNotification);
  juce::String st = mS.audio().job() == AudioEngine::Job::Bridge ? "Bridge live" : "Bridge stopped";
  st << "  |  signal " << (m.signalPresent.load() ? "present" : "none") << ", " << juce::String(m.activeSeconds.load(), 1)
     << " s  |  latency " << mS.audio().bridge().latencySamples() << " smp";
  mState.setText(st, juce::dontSendNotification);
  static int tick = 0;
  if (++tick % 10 == 0 && mStep <= 5) // pre-flight during setup/profiling steps
    mChecks.setChecks(npb::preflightChecks(snapshot()));
}

void ConversionPage::updateStep()
{
  const auto& steps = npb::profilingSteps();
  const auto& st = steps[static_cast<std::size_t>(juce::jlimit(0, (int)steps.size() - 1, mStep))];
  juce::String t;
  t << st.title << "\n\n";
  for (const auto& i : st.instructions)
    t << "- " << i << "\n\n";
  mInstructions->setText(t, false);
  const bool hasProj = mS.hasProject();
  mLoad.setEnabled(hasProj);
  mProfiled.setEnabled(hasProj);
  mRefined.setEnabled(hasProj);
}

// ================================================================= CompatibilityPage
CompatibilityPage::CompatibilityPage(AppState& s)
: Page("Kemper Compatibility", "What this app produces, which Kemper systems support it, and the project's readiness.")
, mS(s)
{
  mText = makeReadout();
  addAndMakeVisible(*mText);
  addAndMakeVisible(mCabinet);
  addAndMakeVisible(mCabLabel);
  addAndMakeVisible(mLoadIr);
  addAndMakeVisible(mChecks);
  mCabinet.addItem("Not set", 1);
  mCabinet.addItem("Capture includes cabinet + mic (Studio Profile)", 2);
  mCabinet.addItem("Amp-only: apply a cab IR in the bridge (Studio Profile)", 3);
  mCabinet.addItem("Amp-only: DI Profile (OS 14+) / Direct Amp Profile", 4);
  mCabinet.onChange = [this] {
    if (!mS.hasProject())
      return;
    const npb::CabinetMode modes[] = {npb::CabinetMode::Unknown, npb::CabinetMode::IncludedInCapture,
                                      npb::CabinetMode::BridgeIr, npb::CabinetMode::DirectAmp};
    mS.project().cabinet = modes[juce::jlimit(0, 3, mCabinet.getSelectedId() - 1)];
    mS.saveProject();
    refresh();
  };
  mLoadIr.onClick = [this] {
    mChooser = std::make_unique<juce::FileChooser>("Cabinet impulse response", juce::File(), "*.wav");
    mChooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [this](const juce::FileChooser& fc) {
                            const auto f = fc.getResult();
                            if (f == juce::File() || !mS.hasProject())
                              return;
                            // copy into the project so the project stays self-contained
                            const auto dst = juce::File(mS.project().folder).getChildFile("cab_" + f.getFileName());
                            f.copyFileTo(dst);
                            mS.project().cabIrPath = dst.getFullPathName().toStdString();
                            mS.project().cabinet = npb::CabinetMode::BridgeIr;
                            mS.saveProject();
                            refresh();
                          });
  };
  mS.addChangeListener(this);
  refresh();
}

CompatibilityPage::~CompatibilityPage() { mS.removeChangeListener(this); }

void CompatibilityPage::resized()
{
  auto r = content();
  auto row = r.removeFromTop(30);
  mCabLabel.setBounds(row.removeFromLeft(120));
  mCabinet.setBounds(row.removeFromLeft(420).reduced(0, 2));
  row.removeFromLeft(10);
  mLoadIr.setBounds(row.removeFromLeft(170).reduced(0, 2));
  r.removeFromTop(10);
  mChecks.setBounds(r.removeFromTop(6 * 22 + 6));
  r.removeFromTop(8);
  mText->setBounds(r);
}

void CompatibilityPage::refresh()
{
  juce::String t;
  t << "WHAT YOU GET\n"
    << "A genuine Kemper Profile, created by the Kemper PROFILER itself while it measures the NAM model through the\n"
    << "bridge, exactly as it would measure a physical amplifier. Kemper Profile/Rig files are proprietary and\n"
    << "undocumented, and there is no public SDK for creating them, so this app never writes .krig/.kipr files and\n"
    << "never labels any other file as a Kemper Profile. It registers the Rig you export from Rig Manager.\n\n"
    << "SUPPORTED KEMPER SYSTEMS\n"
    << "- Any PROFILER model that can create Profiles (Head, Rack, Stage, PowerHead/PowerRack; Profiler Player\n"
    << "  from OS 14.0 on). Recommended: PROFILER OS 14.x (Profiling 2.0 on MK 2 models and Player).\n"
    << "- Kemper Rig Manager 4.0.53 or newer for OS 14 (remote profiling, library, export).\n"
    << "- Earlier OS versions profile with the classic engine; the workflow is the same.\n"
    << "- Liquid Profiling: assign a tone-stack model on the Kemper afterwards if wanted; the app does not set it.\n\n"
    << "WHAT TRANSFERS AND WHAT DOES NOT\n"
    << "- Profiling captures the model at one setting: gain structure, frequency response, distortion character and\n"
    << "  dynamics as the Kemper's profiling engine represents them.\n"
    << "- How closely the Profile matches the NAM model is measured, not assumed: use A/B Sound Comparison.\n"
    << "- NAM models carry no hiss or hum; profiles of them are correspondingly noise-free.\n";
  mText->setText(t, false);

  if (!mS.hasProject())
  {
    mChecks.setChecks({{"Project", npb::CheckState::Fail, "Open a project first."}});
    return;
  }
  const auto& p = mS.project();
  mCabinet.setSelectedId(1 + static_cast<int>(p.cabinet), juce::dontSendNotification);
  mLoadIr.setEnabled(true);
  std::vector<npb::Check> c;
  c.push_back({"Model loads in NAM core", npb::CheckState::Pass, p.info.architecture + " " + p.info.formatVersion});
  c.push_back({"Mono model", npb::CheckState::Pass, "Kemper profiles mono reference amps."});
  c.push_back({"Calibrated input", mS.effectiveInputLevelDbu() ? npb::CheckState::Pass : npb::CheckState::Warn,
               mS.effectiveInputLevelDbu() ? "Input level known." : "Enter capture level on the Analyzer page."});
  c.push_back({"Cabinet handling", p.cabinet == npb::CabinetMode::Unknown ? npb::CheckState::Warn : npb::CheckState::Pass,
               npb::toString(p.cabinet) + std::string(p.cabIrPath.empty() ? "" : " (" + p.cabIrPath + ")")});
  c.push_back({"Verified by measurement", p.verifications.empty() ? npb::CheckState::Pending : npb::CheckState::Pass,
               p.verifications.empty() ? "No A/B verification yet."
                                       : "Best mean band error " + juce::String(p.verifications.back().bandMeanAbsDb, 2).toStdString() + " dB"});
  c.push_back({"Kemper Rig registered", p.kemperRigs.empty() ? npb::CheckState::Pending : npb::CheckState::Pass,
               p.kemperRigs.empty() ? "Export from Rig Manager, then register in Export Center." : p.kemperRigs.back().rigName});
  mChecks.setChecks(c);
}
