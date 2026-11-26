#pragma once
// The eight main sections of the application.
#include "AppState.h"
#include "Ui.h"

// 1. NAM Import -------------------------------------------------------------------
class ImportPage : public ui::Page, public juce::FileDragAndDropTarget, private juce::ChangeListener
{
public:
  explicit ImportPage(AppState& s);
  ~ImportPage() override;
  void resized() override;
  void paintOverChildren(juce::Graphics&) override;
  bool isInterestedInFileDrag(const juce::StringArray&) override { return true; }
  void fileDragEnter(const juce::StringArray&, int, int) override { mDragging = true; repaint(); }
  void fileDragExit(const juce::StringArray&) override { mDragging = false; repaint(); }
  void filesDropped(const juce::StringArray& files, int, int) override;

private:
  void changeListenerCallback(juce::ChangeBroadcaster*) override { refresh(); }
  void importPaths(const juce::StringArray& paths);
  void refresh();
  AppState& mS;
  juce::TextButton mImportFiles{"Import .nam files..."}, mImportFolder{"Import folder..."};
  std::unique_ptr<juce::TextEditor> mLog, mCurrent;
  std::unique_ptr<juce::FileChooser> mChooser;
  bool mDragging = false;
};

// 2. NAM Model Analyzer -------------------------------------------------------------
class AnalyzerPage : public ui::Page, private juce::ChangeListener
{
public:
  explicit AnalyzerPage(AppState& s);
  ~AnalyzerPage() override;
  void resized() override;
  void pageShown() override { refresh(); }

private:
  void changeListenerCallback(juce::ChangeBroadcaster*) override { refresh(); }
  void refresh();
  void runAnalysis();
  AppState& mS;
  std::unique_ptr<juce::TextEditor> mInfo, mBehaviour;
  juce::TextButton mAnalyse{"Run full analysis"};
  juce::Label mLevelLabel{{}, "Capture input level (dBu at 0 dBFS):"};
  juce::TextEditor mLevel;
  ui::Plot mResponse, mGain;
};

// 3. Conversion Engine (Kemper profiling bridge) ------------------------------------
class ConversionPage : public ui::Page, private juce::Timer, private juce::ChangeListener
{
public:
  explicit ConversionPage(AppState& s);
  ~ConversionPage() override;
  void resized() override;
  void pageShown() override;

private:
  void timerCallback() override;
  void changeListenerCallback(juce::ChangeBroadcaster*) override { updateStep(); }
  void updateStep();
  npb::BridgeSnapshot snapshot();
  AppState& mS;
  juce::ListBox mSteps;
  struct StepModel;
  std::unique_ptr<StepModel> mStepModel;
  std::unique_ptr<juce::TextEditor> mInstructions;
  juce::TextButton mLoad{"Load model into bridge"}, mModel{"Model"}, mBypass{"Bypass"}, mTone{"Test tone"},
    mMute{"Mute"}, mReset{"Reset counters"}, mProfiled{"Kemper finished profiling"}, mRefined{"Refine done"};
  juce::Slider mInGain, mOutGain;
  juce::Label mInLabel{{}, "Input gain (dB)"}, mOutLabel{{}, "Output gain (dB)"}, mState;
  ui::Meter mInMeter, mOutMeter;
  ui::CheckList mChecks;
  int mStep = 0;
};

// 4. Kemper Compatibility -----------------------------------------------------------
class CompatibilityPage : public ui::Page, private juce::ChangeListener
{
public:
  explicit CompatibilityPage(AppState& s);
  ~CompatibilityPage() override;
  void resized() override;
  void pageShown() override { refresh(); }

private:
  void changeListenerCallback(juce::ChangeBroadcaster*) override { refresh(); }
  void refresh();
  AppState& mS;
  juce::ComboBox mCabinet;
  juce::Label mCabLabel{{}, "Cabinet handling:"};
  juce::TextButton mLoadIr{"Load cabinet IR..."};
  ui::CheckList mChecks;
  std::unique_ptr<juce::TextEditor> mText;
  std::unique_ptr<juce::FileChooser> mChooser;
};

// 5. Audio Calibration --------------------------------------------------------------
class CalibrationPage : public ui::Page, private juce::ChangeListener
{
public:
  explicit CalibrationPage(AppState& s);
  ~CalibrationPage() override;
  void resized() override;
  void pageShown() override;

private:
  void changeListenerCallback(juce::ChangeBroadcaster*) override;
  void refreshChannels();
  void runLoopback();
  void computeGains();
  AppState& mS;
  std::unique_ptr<juce::AudioDeviceSelectorComponent> mSelector;
  juce::ComboBox mIn, mOut;
  juce::Label mInL{{}, "Bridge input (from Kemper SEND/DIRECT OUT)"}, mOutL{{}, "Bridge output (to Kemper RETURN)"};
  juce::TextEditor mIfaceIn, mIfaceOut;
  juce::Label mIfaceInL{{}, "Interface input dBu @ 0 dBFS"}, mIfaceOutL{{}, "Interface output dBu @ 0 dBFS"};
  juce::TextButton mLoop{"Run loop-back test"}, mGains{"Compute bridge gains"};
  std::unique_ptr<juce::TextEditor> mResult;
};

// 6. A/B Sound Comparison -----------------------------------------------------------
class ABPage : public ui::Page, private juce::Timer, private juce::ChangeListener
{
public:
  explicit ABPage(AppState& s);
  ~ABPage() override;
  void resized() override;
  void pageShown() override { refresh(); }

private:
  void timerCallback() override;
  void changeListenerCallback(juce::ChangeBroadcaster*) override { refresh(); }
  void refresh();
  void loadDi();
  void renderNam();
  void loadKemper();
  void reampKemper();
  void analyseKemper();
  void compare();
  void saveVerification();
  AppState& mS;
  juce::TextButton mDi{"Load DI..."}, mSynth{"Use synthetic DI"}, mRender{"Render NAM (A)"},
    mLoadB{"Load Kemper recording (B)..."}, mReamp{"Re-amp through Kemper (B)"}, mAnalyseB{"Measure Kemper behaviour"},
    mCompare{"Compare"}, mPlay{"Play"}, mToggle{"A"}, mSave{"Save verification"};
  ui::Plot mDiff;
  std::unique_ptr<juce::TextEditor> mResults;
  juce::Label mDiLabel;
  std::unique_ptr<juce::FileChooser> mChooser;
  double mProgress = 0;
  juce::ProgressBar mBar{mProgress};
};

// 7. Profile Management -------------------------------------------------------------
class LibraryPage : public ui::Page, private juce::TableListBoxModel, private juce::ChangeListener
{
public:
  explicit LibraryPage(AppState& s);
  ~LibraryPage() override;
  void resized() override;
  void pageShown() override { refresh(); }

private:
  int getNumRows() override { return static_cast<int>(mRows.size()); }
  void paintRowBackground(juce::Graphics&, int row, int w, int h, bool selected) override;
  void paintCell(juce::Graphics&, int row, int col, int w, int h, bool selected) override;
  void selectedRowsChanged(int row) override;
  void cellDoubleClicked(int row, int, const juce::MouseEvent&) override;
  void changeListenerCallback(juce::ChangeBroadcaster*) override {}
  void refresh();
  void showDetails();
  AppState& mS;
  std::vector<npb::ConversionProject> mRows;
  juce::TableListBox mTable;
  juce::TextButton mOpen{"Open"}, mRename{"Rename"}, mIntegrity{"Verify integrity"}, mReveal{"Show in folder"},
    mDelete{"Delete project"}, mSaveNotes{"Save notes"};
  juce::TextEditor mNotes, mTags;
  juce::Label mNotesL{{}, "Notes"}, mTagsL{{}, "Tags (comma separated)"};
  std::unique_ptr<juce::TextEditor> mDetails;
};

// 8. Export Center ------------------------------------------------------------------
class ExportPage : public ui::Page, private juce::ChangeListener
{
public:
  explicit ExportPage(AppState& s);
  ~ExportPage() override;
  void resized() override;
  void pageShown() override { refresh(); }

private:
  void changeListenerCallback(juce::ChangeBroadcaster*) override { refresh(); }
  void refresh();
  void exportReport();
  void exportRenders();
  void exportBundle();
  void registerRig();
  AppState& mS;
  juce::TextButton mReport{"Export verification report (HTML + JSON)"}, mRenders{"Export A/B renders (WAV)"},
    mBundle{"Export project bundle (.zip)"}, mRig{"Register Kemper rig exported from Rig Manager..."},
    mReveal{"Open project folder"};
  std::unique_ptr<juce::TextEditor> mText;
  std::unique_ptr<juce::FileChooser> mChooser;
};
