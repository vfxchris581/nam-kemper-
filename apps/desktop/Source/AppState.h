#pragma once
// Application-wide state shared by all pages: library, current project, audio engine,
// cached measurements and a background worker for long offline jobs.
#include <JuceHeader.h>

#include <optional>

#include "AudioEngine.h"
#include "npb/Analysis.h"
#include "npb/Compare.h"
#include "npb/Project.h"
#include "npb/Refinement.h"
#include "npb/Signals.h"

class AppState : public juce::ChangeBroadcaster
{
public:
  AppState();
  ~AppState() override;

  juce::PropertiesFile& settings() { return *mProps.getUserSettings(); }
  AudioEngine& audio() { return mAudio; }
  npb::ProfileLibrary& library() { return *mLibrary; }

  // ---- current project
  bool hasProject() const { return mProject.has_value(); }
  npb::ConversionProject& project() { return *mProject; }
  void openProject(const npb::ConversionProject& p);
  void saveProject();
  void closeProject();
  std::optional<double> effectiveInputLevelDbu() const;

  // ---- cached measurements for the current project
  std::optional<npb::AnalysisReport> namAnalysis, kemperAnalysis;
  std::optional<npb::ComparisonReport> comparison;
  std::optional<npb::RefinementPlan> plan;
  std::vector<npb::RefinementIteration> iterations;

  // DI used for A/B verification
  npb::Signal di;
  double diRate = 48000;
  std::vector<npb::Segment> diSegments;
  bool diSynthetic = true;
  juce::String diName;
  npb::Signal renderA, renderB; // A = NAM, B = Kemper re-amp (same rate as DI)

  // loop-back result
  bool loopbackMeasured = false;
  long loopbackLatency = 0;

  // ---- background jobs: work runs off the message thread; done() runs on it.
  void runJob(const juce::String& name, std::function<void()> work, std::function<void()> done);
  bool busy() const { return mBusy.load(); }
  juce::String busyName() const { return mBusyName; }

  void setStatus(const juce::String& s);
  juce::String status() const { return mStatus; }

  // Loads the project's model into the bridge (with cab IR if selected), applying gains.
  juce::String loadBridge();

private:
  juce::ApplicationProperties mProps;
  std::unique_ptr<npb::ProfileLibrary> mLibrary;
  std::optional<npb::ConversionProject> mProject;
  AudioEngine mAudio;
  juce::ThreadPool mPool{1};
  std::atomic<bool> mBusy{false};
  juce::String mBusyName, mStatus;
};
