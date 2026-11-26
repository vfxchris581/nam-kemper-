#include "Pages.h"

#include "npb/NamModel.h"
#include "npb/Report.h"

using namespace ui;

// ================================================================= ImportPage
ImportPage::ImportPage(AppState& s)
: Page("NAM Import", "Drop .nam files or folders here. Originals are never modified; each model becomes a conversion project.")
, mS(s)
{
  mLog = makeReadout();
  mCurrent = makeReadout();
  for (auto* c : {static_cast<juce::Component*>(&mImportFiles), static_cast<juce::Component*>(&mImportFolder),
                  static_cast<juce::Component*>(mLog.get()), static_cast<juce::Component*>(mCurrent.get())})
    addAndMakeVisible(c);
  styleButton(mImportFiles, true);
  mImportFiles.onClick = [this] {
    mChooser = std::make_unique<juce::FileChooser>("Import NAM models", juce::File(), "*.nam");
    mChooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles |
                            juce::FileBrowserComponent::canSelectMultipleItems,
                          [this](const juce::FileChooser& fc) {
                            juce::StringArray p;
                            for (const auto& f : fc.getResults())
                              p.add(f.getFullPathName());
                            importPaths(p);
                          });
  };
  mImportFolder.onClick = [this] {
    mChooser = std::make_unique<juce::FileChooser>("Import all .nam files in a folder");
    mChooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                          [this](const juce::FileChooser& fc) {
                            if (fc.getResult() != juce::File())
                              importPaths({fc.getResult().getFullPathName()});
                          });
  };
  mS.addChangeListener(this);
  refresh();
}

ImportPage::~ImportPage() { mS.removeChangeListener(this); }

void ImportPage::resized()
{
  auto r = content();
  auto top = r.removeFromTop(150); // drop zone
  auto buttons = top.removeFromBottom(36);
  mImportFiles.setBounds(buttons.removeFromLeft(200).reduced(0, 2));
  buttons.removeFromLeft(10);
  mImportFolder.setBounds(buttons.removeFromLeft(160).reduced(0, 2));
  r.removeFromTop(10);
  mCurrent->setBounds(r.removeFromTop(170));
  r.removeFromTop(10);
  mLog->setBounds(r);
}

void ImportPage::paintOverChildren(juce::Graphics& g)
{
  auto zone = content().removeFromTop(108).toFloat();
  g.setColour(mDragging ? colours::accent.withAlpha(0.25f) : colours::panel);
  g.fillRoundedRectangle(zone, 8.0f);
  g.setColour(mDragging ? colours::accent : colours::panelLight);
  g.drawRoundedRectangle(zone.reduced(1), 8.0f, 2.0f);
  g.setColour(colours::textDim);
  g.setFont(16.0f);
  g.drawText("Drag and drop NAM models (.nam) or folders", zone, juce::Justification::centred);
}

void ImportPage::filesDropped(const juce::StringArray& files, int, int)
{
  mDragging = false;
  repaint();
  importPaths(files);
}

void ImportPage::importPaths(const juce::StringArray& paths)
{
  if (paths.isEmpty())
    return;
  std::vector<std::string> p;
  for (const auto& s : paths)
    p.push_back(s.toStdString());
  auto results = std::make_shared<std::vector<npb::ConversionProject>>();
  auto errors = std::make_shared<std::vector<std::string>>();
  mS.runJob("Importing models", [this, p, results, errors] { *results = mS.library().importBatch(p, errors.get()); },
            [this, results, errors] {
              juce::String log = mLog->getText();
              for (const auto& r : *results)
              {
                log << "Imported  " << r.name << "  [" << r.info.architecture << ", " << (int)r.info.weightCount
                    << " weights, " << r.info.sampleRate << " Hz]\n";
                for (const auto& w : r.info.warnings)
                  log << "   note: " << w << "\n";
              }
              for (const auto& e : *errors)
                log << "REJECTED  " << e << "\n";
              mLog->setText(log, false);
              mLog->moveCaretToEnd();
              if (!results->empty())
                mS.openProject(results->back());
              mS.setStatus(juce::String((int)results->size()) + " imported, " + juce::String((int)errors->size()) +
                           " rejected");
            });
}

void ImportPage::refresh()
{
  if (!mS.hasProject())
  {
    mCurrent->setText("No project open. Import a model or open one in Profile Management.", false);
    return;
  }
  const auto& p = mS.project();
  juce::String t;
  t << "Current project: " << p.name << "\n"
    << "Stage:           " << npb::toString(p.stage) << "\n"
    << "Source file:     " << p.namOriginalPath << "\n"
    << "Project copy:    " << p.namCopyPath << " (read-only)\n"
    << "SHA-256:         " << p.namSha256 << "\n"
    << "Gear:            " << p.info.gearMake << " " << p.info.gearModel << " (" << p.info.gearType << ")\n"
    << "Category:        " << p.info.inferredCategory() << "\n";
  mCurrent->setText(t, false);
}

// ================================================================= AnalyzerPage
AnalyzerPage::AnalyzerPage(AppState& s)
: Page("NAM Model Analyzer", "Architecture, metadata, calibration and measured behaviour of the source model.")
, mS(s)
{
  mInfo = makeReadout();
  mBehaviour = makeReadout();
  addAndMakeVisible(*mInfo);
  addAndMakeVisible(*mBehaviour);
  addAndMakeVisible(mAnalyse);
  addAndMakeVisible(mLevelLabel);
  addAndMakeVisible(mLevel);
  addAndMakeVisible(mResponse);
  addAndMakeVisible(mGain);
  styleButton(mAnalyse, true);
  mResponse.setRange(30, 16000, -30, 50, true);
  mGain.setRange(-60, 0, -60, 10, false);
  mGain.setLabels("input dBFS", "output dBFS");
  mLevel.setInputRestrictions(8, "-0123456789.");
  mLevel.onReturnKey = mLevel.onFocusLost = [this] {
    if (!mS.hasProject())
      return;
    if (mLevel.getText().isEmpty())
      mS.project().userInputLevelDbu.reset();
    else
      mS.project().userInputLevelDbu = mLevel.getText().getDoubleValue();
    mS.saveProject();
    mS.sendChangeMessage();
  };
  mAnalyse.onClick = [this] { runAnalysis(); };
  mS.addChangeListener(this);
  refresh();
}

AnalyzerPage::~AnalyzerPage() { mS.removeChangeListener(this); }

void AnalyzerPage::resized()
{
  auto r = content();
  auto left = r.removeFromLeft(r.getWidth() / 3);
  auto controls = left.removeFromTop(64);
  mAnalyse.setBounds(controls.removeFromTop(30).withWidth(200));
  controls.removeFromTop(4);
  mLevelLabel.setBounds(controls.removeFromLeft(230));
  mLevel.setBounds(controls.removeFromLeft(70).reduced(0, 3));
  left.removeFromTop(6);
  mInfo->setBounds(left.removeFromTop(left.getHeight() / 2));
  left.removeFromTop(6);
  mBehaviour->setBounds(left);
  r.removeFromLeft(12);
  mResponse.setBounds(r.removeFromTop(r.getHeight() / 2).reduced(0, 2));
  r.removeFromTop(8);
  mGain.setBounds(r);
}

void AnalyzerPage::refresh()
{
  mAnalyse.setEnabled(mS.hasProject() && !mS.busy());
  if (!mS.hasProject())
  {
    mInfo->setText("Open or import a NAM model first.", false);
    return;
  }
  const auto& i = mS.project().info;
  mInfo->setText(juce::String(npb::modelInfoToJson(i)), false);
  if (i.inputLevelDbu)
  {
    mLevel.setText(juce::String(*i.inputLevelDbu, 2), false);
    mLevel.setEnabled(false);
    mLevelLabel.setText("Input level from model (dBu):", juce::dontSendNotification);
  }
  else
  {
    mLevel.setEnabled(true);
    mLevel.setText(mS.project().userInputLevelDbu ? juce::String(*mS.project().userInputLevelDbu, 2) : juce::String(),
                   false);
  }
  if (!mS.namAnalysis)
  {
    mBehaviour->setText("Run the analysis to measure frequency response at three drive levels, harmonics, gain "
                        "structure, compression, attack/sag dynamics and noise.",
                        false);
    mResponse.setSeries({});
    mGain.setSeries({});
    return;
  }
  const auto& a = *mS.namAnalysis;
  juce::String t;
  t << "Small-signal gain     " << fmt(a.smallSignalGainDb) << " dB\n"
    << "Compression -60..-6   " << fmt(a.compressionDb) << " dB\n"
    << "Knee (input)          " << fmt(a.kneeInputDbfs) << " dBFS\n"
    << "Attack 10-90%         " << fmt(a.dynamics.attackMs) << " ms\n"
    << "Overshoot             " << fmt(a.dynamics.overshootDb, 2) << " dB\n"
    << "Sag                   " << fmt(a.dynamics.sagDb, 2) << " dB\n"
    << "Recovery              " << fmt(a.dynamics.recoveryMs) << " ms\n"
    << "Noise (silent input)  " << fmt(a.noiseFloorDbfs) << " dBFS, DC " << fmt(a.dcOffset, 5) << "\n";
  for (const auto& h : a.harmonics)
    t << "THD " << fmt(h.fundamentalHz, 0) << " Hz @" << fmt(h.inputLevelDbfs, 0) << " dBFS: " << fmt(h.thdPercent, 2)
      << "%  even/odd " << fmt(h.evenOddRatioDb) << " dB\n";
  if (a.resampled)
    t << "\n(model ran at its native rate; analysis signals were resampled)\n";
  mBehaviour->setText(t, false);

  std::vector<Plot::Series> rs;
  const juce::Colour cols[] = {colours::good, colours::accent, colours::bad};
  double lo = 1e9, hi = -1e9;
  for (std::size_t l = 0; l < a.response.size(); ++l)
  {
    const auto& c = a.response[l];
    rs.push_back({"in " + fmt(c.inputLevelDbfs, 0) + " dBFS", c.freqs, c.db, cols[l % 3]});
    for (double v : c.db)
    {
      lo = std::min(lo, v);
      hi = std::max(hi, v);
    }
  }
  mResponse.setRange(30, 16000, std::floor(lo / 6) * 6 - 6, std::ceil(hi / 6) * 6 + 6, true);
  mResponse.setSeries(rs);
  std::vector<double> gx, gy;
  for (const auto& p : a.gainCurve)
  {
    gx.push_back(p.inputDbfs);
    gy.push_back(p.outputDbfs);
  }
  mGain.setSeries({{"gain curve (440 Hz)", gx, gy, colours::accent}, {"unity", {-60, 0}, {-60, 0}, colours::textDim}});
}

void AnalyzerPage::runAnalysis()
{
  if (!mS.hasProject())
    return;
  const std::string path = mS.project().namCopyPath;
  auto result = std::make_shared<npb::AnalysisReport>();
  mS.runJob("Analysing model",
            [path, result] {
              npb::NamAmp amp(path);
              npb::AnalysisOptions opt;
              opt.fs = amp.nativeSampleRate();
              *result = npb::analyseProcessor(amp, opt);
            },
            [this, result] {
              mS.namAnalysis = *result;
              if (mS.project().stage == npb::ProjectStage::Imported)
                mS.project().stage = npb::ProjectStage::Analyzed;
              mS.saveProject();
              // keep the analysis with the project
              juce::File(mS.project().folder).getChildFile("analysis_nam.json").replaceWithText(npb::analysisToJson(*result));
              mS.setStatus("Analysis complete");
            });
}
