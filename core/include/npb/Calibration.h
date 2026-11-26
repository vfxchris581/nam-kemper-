#pragma once
// Level calibration between the analog world (Kemper DIRECT OUT/SEND, interface
// converters, Kemper RETURN) and the NAM model's digital input/output.
#include <optional>
#include <string>
#include <vector>

namespace npb
{
struct InterfaceCalibration
{
  // Analog level in dBu that produces 0 dBFS at the interface input / that the interface
  // output produces at 0 dBFS. From the interface spec sheet or measured with a meter.
  double inputDbuAt0dBFS = 12.0;
  double outputDbuAt0dBFS = 12.0;
  bool measured = false; // true if derived from a loop-back measurement
};

struct BridgeGains
{
  double inputGainDb = 0;   // applied before the NAM model
  double outputGainDb = 0;  // applied after the NAM model (and cab IR)
  std::vector<std::string> notes;
  bool modelCalibrated = false; // NAM file carries input_level_dbu
};

// inputGain: a voltage V dBu at the interface input reads (V - ifaceIn) dBFS; the NAM model
// expects (V - namIn) dBFS for the same voltage, so gain = ifaceIn - namIn.
// outputGain: chosen so the model's measured worst-case peak lands at `targetPeakDbfs`
// at the interface output (headroom for the Kemper RETURN, never clipping).
BridgeGains computeBridgeGains(const InterfaceCalibration& iface, std::optional<double> namInputDbu,
                               double modelWorstCasePeakDbfs, double targetPeakDbfs = -6.0);

// Loop-back measurement: given the played click train and the recorded return, find
// round-trip latency (samples) and the level difference (dB) of the loop.
struct LoopbackResult
{
  long latencySamples = 0;
  double gainDb = 0;
  double correlation = 0;
  bool ok = false;
  std::string message;
};
LoopbackResult analyseLoopback(const std::vector<float>& played, const std::vector<float>& recorded, double fs);
} // namespace npb
