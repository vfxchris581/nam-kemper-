#include "npb/Workflow.h"

#include <cmath>
#include <sstream>

namespace npb
{
const std::vector<WorkflowStep>& profilingSteps()
{
  static const std::vector<WorkflowStep> steps = {
    {"wiring",
     "1. Connect the Kemper to your audio interface",
     {"Kemper DIRECT OUTPUT / SEND  ->  interface line input (balanced cable, or a DI/reamp box if the input is "
      "instrument-only).",
      "Interface line output  ->  Kemper RETURN INPUT (on PROFILER models with two returns: RETURN 1).",
      "Monitor the Kemper's MAIN or MONITOR output as usual; do not monitor the interface output directly while "
      "profiling.",
      "In this app: Audio Calibration -> select the interface, choose the input/output channels you wired."}},
    {"rate",
     "2. Set the sample rate",
     {"Set the interface to the model's native rate (shown on the NAM Model Analyzer page, usually 48 kHz) so that no "
      "resampling happens. The Kemper link is analog, so its internal rate does not matter here.",
      "Choose the smallest buffer that runs without dropouts (128 or 256 samples). Latency is tolerated by profiling, "
      "dropouts are not."}},
    {"calibrate",
     "3. Calibrate levels",
     {"Enter the interface's input and output level at 0 dBFS (dBu) from its spec sheet, or measure them.",
      "Run the loop-back test (patch interface output to input) to confirm routing and measure round-trip latency.",
      "If the NAM file has no input_level_dbu, enter the level the capture was made at; otherwise the model's gain "
      "structure is only approximate."}},
    {"cabinet",
     "4. Decide how the cabinet is handled",
     {"Capture includes cab + mic: profile it as a normal Studio Profile.",
      "Amp-only capture, PROFILER OS 14 or newer (Profiling 2.0): profile it without a cab IR in the bridge. The "
      "Kemper labels it a DI Profile; complete it on the Kemper with an imported impulse response or a cabinet "
      "merged from another Profile.",
      "Amp-only capture on older OS versions: either load a cabinet IR in the bridge (Studio Profile), or create a "
      "Direct Amp Profile and merge it with a cabinet as described in the Kemper Main Manual."}},
    {"kemper",
     "5. Prepare the Kemper",
     {"Recommended: PROFILER OS 14.x with Rig Manager 4.0.53 or newer (Profiling 2.0 on MK 2 models and the "
      "Player). Older OS versions still work with the classic profiling engine.",
      "Select an empty Rig slot, enter Profiling mode (or use Rig Manager's remote profiling).",
      "Switch between 'Reference Amp' and 'Kemper Amp': you should hear the NAM model through the bridge as the "
      "reference amp.",
      "Do not use any noise gate anywhere in the loop; this app never applies one."}},
    {"profile",
     "6. Run the profile",
     {"Leave the bridge in 'Model' mode with the pre-flight checks green.",
      "Start profiling on the Kemper and do not touch levels until it finishes.",
      "Afterwards check the post-profiling report: any clip or dropout during measurement means re-profile."}},
    {"refine",
     "7. Refine",
     {"Start Kemper 'Refine' and play through the bridge for ~30 s: chords, single notes, palm mutes, soft and hard "
      "picking.",
      "Store the Rig on the Kemper with a clear name."}},
    {"verify",
     "8. Verify against the original",
     {"Verification renders a DI through the NAM model and re-amps the same DI through the Kemper Profile "
      "(via Kemper USB audio re-amping or an interface + reamp box), then compares them.",
      "Apply the suggested corrections (Graphic EQ, Amp parameters), re-amp and re-verify until the measurement stops "
      "improving.",
      "Listen to the loudness-matched A/B before accepting."}},
    {"export",
     "9. Export from Rig Manager",
     {"In Kemper Rig Manager: drag the stored Rig to your Local Library and export it (.krig).",
      "Register the exported file in Profile Management so the project links model, measurements and the Kemper "
      "Rig. This app never writes Kemper files itself."}},
  };
  return steps;
}

std::vector<Check> preflightChecks(const BridgeSnapshot& s)
{
  std::vector<Check> c;
  auto add = [&](std::string label, CheckState st, std::string detail) { c.push_back({std::move(label), st, std::move(detail)}); };

  add("NAM model loaded", s.modelLoaded ? CheckState::Pass : CheckState::Fail,
      s.modelLoaded ? "Model is active in the bridge." : "Load a model on the NAM Import page.");
  add("Audio running", s.audioRunning ? CheckState::Pass : CheckState::Fail,
      s.audioRunning ? "Audio device is running." : "Start the audio device on the Audio Calibration page.");
  // Checks that need live audio stay "pending" until the bridge is running, so nothing
  // shows green before it has actually been measured.
  const CheckState live = s.audioRunning ? CheckState::Pass : CheckState::Pending;
  {
    std::ostringstream o;
    o << "Device " << s.deviceRate << " Hz, model " << s.modelRate << " Hz.";
    add("No resampling", !s.audioRunning ? CheckState::Pending : (s.resampling ? CheckState::Warn : CheckState::Pass),
        o.str() + (s.resampling ? " Set the interface to the model rate to avoid sample-rate conversion." : ""));
  }
  add("Buffer size", !s.audioRunning ? CheckState::Pending : (s.bufferSize <= 512 ? CheckState::Pass : CheckState::Warn),
      "Buffer " + std::to_string(s.bufferSize) + " samples.");
  add("Input calibration", s.modelCalibrated ? CheckState::Pass : CheckState::Warn,
      s.modelCalibrated ? "Gain structure is calibrated." : "Model input level unknown: gain structure approximate.");
  add("Loop-back measured", s.loopbackMeasured ? CheckState::Pass : CheckState::Warn,
      s.loopbackMeasured ? "Round-trip latency " + std::to_string(s.loopbackLatency) + " samples."
                         : "Recommended: run the loop-back test once per interface setup.");
  {
    const bool cabOk = s.cabinet == CabinetMode::IncludedInCapture || s.cabinet == CabinetMode::DirectAmp ||
                       (s.cabinet == CabinetMode::BridgeIr && s.cabIrLoaded);
    add("Cabinet handling", cabOk ? CheckState::Pass : (s.cabinet == CabinetMode::Unknown ? CheckState::Warn : CheckState::Fail),
        s.cabinet == CabinetMode::Unknown ? "Tell the app whether the capture includes a cabinet."
        : cabOk                           ? "Cabinet mode set."
                                          : "Cabinet IR mode selected but no IR loaded.");
  }
  add("Input not clipping", s.inClips == 0 ? live : CheckState::Fail,
      s.inClips == 0 ? "No input overs." : std::to_string(s.inClips) + " input overs: lower the interface input gain.");
  add("Output headroom", s.outPeakDb < -1.0 && s.outClips == 0 ? live : CheckState::Fail,
      "Output peak " + std::to_string(static_cast<int>(std::lround(s.outPeakDb))) + " dBFS, overs " +
        std::to_string(s.outClips) + ".");
  add("No dropouts", s.underruns == 0 ? live : CheckState::Fail,
      s.underruns == 0 ? "No dropouts." : std::to_string(s.underruns) + " dropouts: increase the buffer size.");
  return c;
}

std::vector<Check> postProfilingChecks(const BridgeSnapshot& s)
{
  std::vector<Check> c;
  c.push_back({"Kemper signal received", s.activeSeconds > 5.0 ? CheckState::Pass : CheckState::Fail,
               "Signal present for " + std::to_string(static_cast<int>(s.activeSeconds)) + " s at the bridge input."});
  c.push_back({"No clipping during profiling", (s.inClips == 0 && s.outClips == 0) ? CheckState::Pass : CheckState::Fail,
               "Input overs " + std::to_string(s.inClips) + ", output overs " + std::to_string(s.outClips) + "."});
  c.push_back({"No dropouts during profiling", s.underruns == 0 ? CheckState::Pass : CheckState::Fail,
               std::to_string(s.underruns) + " dropouts."});
  return c;
}

bool allPassed(const std::vector<Check>& checks, bool allowWarnings)
{
  for (const auto& c : checks)
    if (c.state == CheckState::Fail || c.state == CheckState::Pending || (!allowWarnings && c.state == CheckState::Warn))
      return false;
  return true;
}
} // namespace npb
