#pragma once
// The guided Kemper profiling workflow: step definitions (shared by the desktop app,
// CLI and docs) and live pre-flight checks evaluated against the bridge state.
#include <string>
#include <vector>

#include "npb/Project.h"

namespace npb
{
enum class CheckState
{
  Pass,
  Warn,
  Fail,
  Pending
};

struct Check
{
  std::string label;
  CheckState state = CheckState::Pending;
  std::string detail;
};

struct WorkflowStep
{
  std::string id;
  std::string title;
  std::vector<std::string> instructions; // ordered, imperative
};

// Static step list (wiring, calibration, Kemper settings, profiling, refine, verify, export).
const std::vector<WorkflowStep>& profilingSteps();

struct BridgeSnapshot
{
  bool modelLoaded = false;
  bool audioRunning = false;
  double deviceRate = 0;
  double modelRate = 0;
  int bufferSize = 0;
  bool resampling = false;
  float inPeakDb = -120, outPeakDb = -120;
  int inClips = 0, outClips = 0;
  bool signalPresent = false;
  double activeSeconds = 0;
  int underruns = 0;
  bool loopbackMeasured = false;
  long loopbackLatency = 0;
  bool modelCalibrated = false;   // NAM input_level_dbu or user value present
  CabinetMode cabinet = CabinetMode::Unknown;
  bool cabIrLoaded = false;
};

// Pre-flight checks before pressing "Start Profiling" on the Kemper.
std::vector<Check> preflightChecks(const BridgeSnapshot& s);
// Post-profiling checks (were there clips/underruns while the Kemper measured?).
std::vector<Check> postProfilingChecks(const BridgeSnapshot& s);
bool allPassed(const std::vector<Check>& checks, bool allowWarnings = true);
} // namespace npb
