#include "npb/NamModel.h"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <stdexcept>

#include "NAM/dsp.h"
#include "NAM/get_dsp.h"
#include "json.hpp"
#include "npb/Sha256.h"

namespace npb
{
using nlohmann::json;

namespace
{
std::string str(const json& j, const char* key)
{
  if (j.is_object() && j.contains(key) && j[key].is_string())
    return j[key].get<std::string>();
  return {};
}

std::optional<double> num(const json& j, const char* key)
{
  if (j.is_object() && j.contains(key) && j[key].is_number())
    return j[key].get<double>();
  return std::nullopt;
}

void walkModel(const json& m, NamModelInfo& info, int depth)
{
  if (!m.is_object() || !m.contains("architecture"))
  {
    info.warnings.push_back("Model entry without 'architecture'");
    return;
  }
  const std::string arch = m["architecture"].get<std::string>();
  if (depth > 0)
    info.subArchitectures.push_back(arch);
  if (m.contains("weights") && m["weights"].is_array())
    info.weightCount += m["weights"].size();

  const json cfg = m.value("config", json::object());
  if (arch == "WaveNet" && cfg.contains("layers") && cfg["layers"].is_array())
  {
    int rf = 1;
    for (const auto& la : cfg["layers"])
    {
      const int k = la.value("kernel_size", 0);
      int dsum = 0;
      if (la.contains("dilations"))
        for (const auto& d : la["dilations"])
          dsum += d.get<int>();
      rf += (k - 1) * dsum;
      info.wavenetChannels = std::max(info.wavenetChannels, la.value("channels", 0));
    }
    info.receptiveFieldSamples = std::max(info.receptiveFieldSamples, rf);
  }
  else if (arch == "LSTM")
  {
    info.lstmLayers = cfg.value("num_layers", 0);
    info.lstmHidden = cfg.value("hidden_size", 0);
  }

  const char* childKeys[] = {"models", "submodels"};
  for (const char* key : childKeys)
    if (cfg.contains(key) && cfg[key].is_array())
      for (const auto& child : cfg[key])
      {
        // SlimmableContainer stores {"max_value":..,"model":{...}}; Sequential stores models directly
        if (child.contains("model"))
          walkModel(child["model"], info, depth + 1);
        else
          walkModel(child, info, depth + 1);
      }
}

std::string lower(std::string s)
{
  std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return s;
}
} // namespace

std::string NamModelInfo::displayName() const
{
  if (!name.empty())
    return name;
  if (!gearMake.empty() || !gearModel.empty())
    return gearMake + (gearMake.empty() ? "" : " ") + gearModel;
  return std::filesystem::path(fileName).stem().string();
}

std::string NamModelInfo::inferredCategory() const
{
  // Uses only what the file states: NAM's tone_type field ("clean", "crunch", "hi_gain", "fuzz", ...)
  const std::string t = lower(toneType);
  if (t.find("clean") != std::string::npos)
    return "clean";
  if (t.find("crunch") != std::string::npos || t.find("overdrive") != std::string::npos)
    return "crunch";
  if (t.find("hi") != std::string::npos || t.find("high") != std::string::npos || t.find("metal") != std::string::npos)
    return "high-gain";
  if (t.find("fuzz") != std::string::npos)
    return "fuzz";
  if (gain && *gain >= 0.0)
  {
    // Fall back to the trainer's gain estimate, clearly labelled as an estimate by the UI.
    if (*gain < 0.15)
      return "clean (estimated)";
    if (*gain < 0.45)
      return "crunch (estimated)";
    return "high-gain (estimated)";
  }
  return "unknown";
}

NamModelInfo inspectNamFile(const std::string& path)
{
  std::ifstream in(path);
  if (!in)
    throw std::runtime_error("Cannot open NAM file: " + path);
  std::stringstream ss;
  ss << in.rdbuf();
  json j;
  try
  {
    j = json::parse(ss.str());
  }
  catch (const std::exception& e)
  {
    throw std::runtime_error("Not a valid NAM file (JSON parse error): " + std::string(e.what()));
  }
  if (!j.is_object() || !j.contains("architecture") || !j.contains("config"))
    throw std::runtime_error("Not a NAM model: missing 'architecture' or 'config'");

  NamModelInfo info;
  info.path = path;
  info.fileName = std::filesystem::path(path).filename().string();
  info.sha256 = sha256Hex(ss.str());
  info.formatVersion = str(j, "version");
  info.architecture = j["architecture"].get<std::string>();
  if (auto sr = num(j, "sample_rate"))
  {
    info.sampleRate = *sr;
    info.sampleRateRecorded = true;
  }
  else
  {
    info.sampleRate = 48000.0;
    info.warnings.push_back("Sample rate not recorded in file; NAM convention (48 kHz) assumed");
  }
  walkModel(j, info, 0);

  const json md = j.value("metadata", json::object());
  if (md.is_object())
  {
    info.name = str(md, "name");
    info.modeledBy = str(md, "modeled_by");
    info.gearMake = str(md, "gear_make");
    info.gearModel = str(md, "gear_model");
    info.gearType = str(md, "gear_type");
    info.toneType = str(md, "tone_type");
    info.loudness = num(md, "loudness");
    info.gain = num(md, "gain");
    info.inputLevelDbu = num(md, "input_level_dbu");
    info.outputLevelDbu = num(md, "output_level_dbu");
    if (md.contains("validation_esr"))
      info.validationEsr = num(md, "validation_esr");
    else if (md.contains("training") && md["training"].is_object())
      info.validationEsr = num(md["training"], "validation_esr");
    if (md.contains("date") && md["date"].is_object())
    {
      const auto& d = md["date"];
      char buf[32];
      std::snprintf(buf, sizeof buf, "%04d-%02d-%02d", d.value("year", 0), d.value("month", 0), d.value("day", 0));
      info.trainingDate = buf;
    }
  }
  if (!info.inputLevelDbu)
    info.warnings.push_back("No input calibration (input_level_dbu); the app will ask for the capture level");
  if (info.gearType.size() && lower(info.gearType).find("amp") == std::string::npos)
    info.warnings.push_back("gear_type is '" + info.gearType + "' — model may not be an amplifier");
  return info;
}

// ---- NamAmp -----------------------------------------------------------------------
NamAmp::NamAmp(const std::string& path)
{
  try
  {
    mDsp = nam::get_dsp(std::filesystem::path(path));
  }
  catch (const std::exception& e)
  {
    throw std::runtime_error("NeuralAmpModelerCore could not load '" + path + "': " + e.what());
  }
  if (!mDsp)
    throw std::runtime_error("NeuralAmpModelerCore returned no model for " + path);
  if (mDsp->NumInputChannels() != 1 || mDsp->NumOutputChannels() != 1)
    throw std::runtime_error("Only mono-in/mono-out NAM models are supported (" + path + ")");
  const double sr = mDsp->GetExpectedSampleRate();
  mNativeRate = sr > 0 ? sr : 48000.0;
  mName = std::filesystem::path(path).stem().string();
}

NamAmp::~NamAmp() = default;

void NamAmp::prepare(double sampleRate, int maxBlockSize)
{
  mScratch.assign(static_cast<std::size_t>(std::max(1, maxBlockSize)), 0.0f);
  mDsp->ResetAndPrewarm(sampleRate, std::max(1, maxBlockSize));
}

void NamAmp::process(const float* in, float* out, int n)
{
  const int maxBlock = static_cast<int>(mScratch.size());
  for (int pos = 0; pos < n; pos += maxBlock)
  {
    const int m = std::min(maxBlock, n - pos);
    for (int i = 0; i < m; ++i)
      mScratch[static_cast<std::size_t>(i)] = in[pos + i] * mInGain;
    float* inPtr = mScratch.data();
    float* outPtr = out + pos;
    mDsp->process(&inPtr, &outPtr, m);
    if (mOutGain != 1.0f)
      for (int i = 0; i < m; ++i)
        outPtr[i] *= mOutGain;
  }
}

bool NamAmp::hasLoudness() const { return mDsp->HasLoudness(); }
double NamAmp::loudness() const { return mDsp->GetLoudness(); }
} // namespace npb
