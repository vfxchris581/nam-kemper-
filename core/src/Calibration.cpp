#include "npb/Calibration.h"

#include <cmath>
#include <sstream>

#include "npb/Dsp.h"

namespace npb
{
BridgeGains computeBridgeGains(const InterfaceCalibration& iface, std::optional<double> namInputDbu,
                               double modelWorstCasePeakDbfs, double targetPeakDbfs)
{
  BridgeGains g;
  std::ostringstream o;
  o.precision(1);
  o << std::fixed;
  if (namInputDbu)
  {
    g.modelCalibrated = true;
    g.inputGainDb = iface.inputDbuAt0dBFS - *namInputDbu;
    o << "Input: interface 0 dBFS = " << iface.inputDbuAt0dBFS << " dBu, model 0 dBFS = " << *namInputDbu
      << " dBu -> input gain " << g.inputGainDb << " dB.";
  }
  else
  {
    g.inputGainDb = 0.0;
    o << "Input: model has no input_level_dbu; unity gain used. Enter the level the capture was made at "
         "(Analyzer page) for a calibrated gain structure.";
  }
  g.notes.push_back(o.str());

  std::ostringstream p;
  p.precision(1);
  p << std::fixed;
  g.outputGainDb = targetPeakDbfs - modelWorstCasePeakDbfs;
  p << "Output: model worst-case peak " << modelWorstCasePeakDbfs << " dBFS -> output gain " << g.outputGainDb
    << " dB (peak target " << targetPeakDbfs << " dBFS, "
    << iface.outputDbuAt0dBFS + targetPeakDbfs << " dBu at the Kemper RETURN).";
  g.notes.push_back(p.str());
  return g;
}

LoopbackResult analyseLoopback(const std::vector<float>& played, const std::vector<float>& recorded, double fs)
{
  LoopbackResult r;
  if (played.empty() || recorded.empty())
  {
    r.message = "No audio recorded.";
    return r;
  }
  const long maxLag = static_cast<long>(0.5 * fs);
  r.latencySamples = bestLag(played, recorded, maxLag, &r.correlation);
  if (r.latencySamples < 0)
  {
    r.message = "Recorded signal precedes playback — wrong channel routing?";
    return r;
  }
  const double pr = rms(played);
  std::vector<float> aligned(recorded.begin() + std::min<long>(r.latencySamples, static_cast<long>(recorded.size())),
                             recorded.end());
  aligned.resize(std::min(aligned.size(), played.size()));
  const double rr = rms(aligned);
  r.gainDb = gainToDb(rr / std::max(pr, 1e-12));
  r.ok = r.correlation > 0.5 && rr > 1e-5;
  std::ostringstream o;
  o.precision(2);
  o << std::fixed << "Round-trip latency " << r.latencySamples << " samples (" << 1000.0 * r.latencySamples / fs
    << " ms), loop gain " << r.gainDb << " dB, correlation " << r.correlation << (r.ok ? "." : " — loop not detected.");
  r.message = o.str();
  return r;
}
} // namespace npb
