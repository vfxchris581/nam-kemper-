#include "npb/Project.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <random>
#include <sstream>
#include <stdexcept>

#include "json.hpp"
#include "npb/Sha256.h"

namespace fs = std::filesystem;
using nlohmann::json;

namespace npb
{
const char* toString(ProjectStage s)
{
  switch (s)
  {
    case ProjectStage::Imported: return "imported";
    case ProjectStage::Analyzed: return "analyzed";
    case ProjectStage::Calibrated: return "calibrated";
    case ProjectStage::Profiled: return "profiled";
    case ProjectStage::Refined: return "refined";
    case ProjectStage::Verified: return "verified";
    case ProjectStage::Exported: return "exported";
  }
  return "imported";
}

ProjectStage stageFromString(const std::string& s)
{
  for (auto st : {ProjectStage::Imported, ProjectStage::Analyzed, ProjectStage::Calibrated, ProjectStage::Profiled,
                  ProjectStage::Refined, ProjectStage::Verified, ProjectStage::Exported})
    if (s == toString(st))
      return st;
  return ProjectStage::Imported;
}

const char* toString(CabinetMode m)
{
  switch (m)
  {
    case CabinetMode::Unknown: return "unknown";
    case CabinetMode::IncludedInCapture: return "included";
    case CabinetMode::BridgeIr: return "bridge_ir";
    case CabinetMode::DirectAmp: return "direct_amp";
  }
  return "unknown";
}

CabinetMode cabinetModeFromString(const std::string& s)
{
  for (auto m : {CabinetMode::Unknown, CabinetMode::IncludedInCapture, CabinetMode::BridgeIr, CabinetMode::DirectAmp})
    if (s == toString(m))
      return m;
  return CabinetMode::Unknown;
}

std::string nowIso8601()
{
  const auto t = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
  std::tm tm{};
#if defined(_WIN32)
  gmtime_s(&tm, &t);
#else
  gmtime_r(&t, &tm);
#endif
  char buf[32];
  std::strftime(buf, sizeof buf, "%Y-%m-%dT%H:%M:%SZ", &tm);
  return buf;
}

namespace
{
std::string makeId(const std::string& name)
{
  std::string slug;
  for (char c : name)
  {
    if (std::isalnum(static_cast<unsigned char>(c)))
      slug += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    else if (!slug.empty() && slug.back() != '-')
      slug += '-';
    if (slug.size() >= 40)
      break;
  }
  while (!slug.empty() && slug.back() == '-')
    slug.pop_back();
  std::random_device rd;
  char suffix[9];
  std::snprintf(suffix, sizeof suffix, "%08x", rd());
  return (slug.empty() ? "model" : slug) + "-" + suffix;
}

template <typename T>
json opt(const std::optional<T>& v)
{
  return v ? json(*v) : json(nullptr);
}
std::optional<double> optD(const json& j, const char* k)
{
  if (j.contains(k) && j[k].is_number())
    return j[k].get<double>();
  return std::nullopt;
}

json infoToJson(const NamModelInfo& i)
{
  return json{{"path", i.path},
              {"file_name", i.fileName},
              {"sha256", i.sha256},
              {"format_version", i.formatVersion},
              {"architecture", i.architecture},
              {"sub_architectures", i.subArchitectures},
              {"weight_count", i.weightCount},
              {"sample_rate", i.sampleRate},
              {"sample_rate_recorded", i.sampleRateRecorded},
              {"receptive_field", i.receptiveFieldSamples},
              {"lstm_layers", i.lstmLayers},
              {"lstm_hidden", i.lstmHidden},
              {"wavenet_channels", i.wavenetChannels},
              {"name", i.name},
              {"modeled_by", i.modeledBy},
              {"gear_make", i.gearMake},
              {"gear_model", i.gearModel},
              {"gear_type", i.gearType},
              {"tone_type", i.toneType},
              {"training_date", i.trainingDate},
              {"loudness", opt(i.loudness)},
              {"gain", opt(i.gain)},
              {"input_level_dbu", opt(i.inputLevelDbu)},
              {"output_level_dbu", opt(i.outputLevelDbu)},
              {"validation_esr", opt(i.validationEsr)},
              {"warnings", i.warnings}};
}

NamModelInfo infoFromJson(const json& j)
{
  NamModelInfo i;
  i.path = j.value("path", "");
  i.fileName = j.value("file_name", "");
  i.sha256 = j.value("sha256", "");
  i.formatVersion = j.value("format_version", "");
  i.architecture = j.value("architecture", "");
  i.subArchitectures = j.value("sub_architectures", std::vector<std::string>{});
  i.weightCount = j.value("weight_count", std::size_t{0});
  i.sampleRate = j.value("sample_rate", 48000.0);
  i.sampleRateRecorded = j.value("sample_rate_recorded", false);
  i.receptiveFieldSamples = j.value("receptive_field", 0);
  i.lstmLayers = j.value("lstm_layers", 0);
  i.lstmHidden = j.value("lstm_hidden", 0);
  i.wavenetChannels = j.value("wavenet_channels", 0);
  i.name = j.value("name", "");
  i.modeledBy = j.value("modeled_by", "");
  i.gearMake = j.value("gear_make", "");
  i.gearModel = j.value("gear_model", "");
  i.gearType = j.value("gear_type", "");
  i.toneType = j.value("tone_type", "");
  i.trainingDate = j.value("training_date", "");
  i.loudness = optD(j, "loudness");
  i.gain = optD(j, "gain");
  i.inputLevelDbu = optD(j, "input_level_dbu");
  i.outputLevelDbu = optD(j, "output_level_dbu");
  i.validationEsr = optD(j, "validation_esr");
  i.warnings = j.value("warnings", std::vector<std::string>{});
  return i;
}

std::string readText(const fs::path& p)
{
  std::ifstream in(p);
  if (!in)
    throw std::runtime_error("Cannot read " + p.string());
  std::stringstream ss;
  ss << in.rdbuf();
  return ss.str();
}

void writeTextAtomic(const fs::path& p, const std::string& text)
{
  const fs::path tmp = p.string() + ".tmp";
  {
    std::ofstream o(tmp, std::ios::binary);
    if (!o)
      throw std::runtime_error("Cannot write " + tmp.string());
    o << text;
  }
  fs::rename(tmp, p);
}
} // namespace

std::string toJson(const ConversionProject& p)
{
  json v = json::array();
  for (const auto& r : p.verifications)
    v.push_back({{"timestamp", r.timestamp},
                 {"di_file", r.diFile},
                 {"kemper_recording", r.kemperRecording},
                 {"band_mean_abs_db", r.bandMeanAbsDb},
                 {"band_max_abs_db", r.bandMaxAbsDb},
                 {"envelope_corr", r.envelopeCorr},
                 {"esr", r.esr},
                 {"latency_samples", r.latencySamples},
                 {"verdict", r.verdict},
                 {"report_path", r.reportPath},
                 {"applied_eq_db", r.appliedEqDb}});
  json k = json::array();
  for (const auto& r : p.kemperRigs)
    k.push_back({{"path", r.path},
                 {"original_path", r.originalPath},
                 {"sha256", r.sha256},
                 {"rig_name", r.rigName},
                 {"registered_at", r.registeredAt}});
  json j{{"format", "nam-profiling-bridge-project"},
         {"format_version", 1},
         {"id", p.id},
         {"name", p.name},
         {"created_at", p.createdAt},
         {"folder", p.folder},
         {"nam_original_path", p.namOriginalPath},
         {"nam_copy_path", p.namCopyPath},
         {"nam_sha256", p.namSha256},
         {"info", infoToJson(p.info)},
         {"user_input_level_dbu", opt(p.userInputLevelDbu)},
         {"cabinet", toString(p.cabinet)},
         {"cab_ir_path", p.cabIrPath},
         {"interface", {{"input_dbu_at_0dbfs", p.interface.inputDbuAt0dBFS},
                        {"output_dbu_at_0dbfs", p.interface.outputDbuAt0dBFS},
                        {"measured", p.interface.measured}}},
         {"input_gain_db", p.inputGainDb},
         {"output_gain_db", p.outputGainDb},
         {"stage", toString(p.stage)},
         {"verifications", v},
         {"kemper_rigs", k},
         {"tags", p.tags},
         {"notes", p.notes}};
  return j.dump(2);
}

ConversionProject projectFromJson(const std::string& text)
{
  const json j = json::parse(text);
  if (j.value("format", "") != "nam-profiling-bridge-project")
    throw std::runtime_error("Not a NAM Profiling Bridge project file");
  ConversionProject p;
  p.id = j.value("id", "");
  p.name = j.value("name", "");
  p.createdAt = j.value("created_at", "");
  p.folder = j.value("folder", "");
  p.namOriginalPath = j.value("nam_original_path", "");
  p.namCopyPath = j.value("nam_copy_path", "");
  p.namSha256 = j.value("nam_sha256", "");
  if (j.contains("info"))
    p.info = infoFromJson(j["info"]);
  p.userInputLevelDbu = optD(j, "user_input_level_dbu");
  p.cabinet = cabinetModeFromString(j.value("cabinet", "unknown"));
  p.cabIrPath = j.value("cab_ir_path", "");
  if (j.contains("interface"))
  {
    p.interface.inputDbuAt0dBFS = j["interface"].value("input_dbu_at_0dbfs", 12.0);
    p.interface.outputDbuAt0dBFS = j["interface"].value("output_dbu_at_0dbfs", 12.0);
    p.interface.measured = j["interface"].value("measured", false);
  }
  p.inputGainDb = j.value("input_gain_db", 0.0);
  p.outputGainDb = j.value("output_gain_db", 0.0);
  p.stage = stageFromString(j.value("stage", "imported"));
  for (const auto& r : j.value("verifications", json::array()))
  {
    VerificationRecord v;
    v.timestamp = r.value("timestamp", "");
    v.diFile = r.value("di_file", "");
    v.kemperRecording = r.value("kemper_recording", "");
    v.bandMeanAbsDb = r.value("band_mean_abs_db", 0.0);
    v.bandMaxAbsDb = r.value("band_max_abs_db", 0.0);
    v.envelopeCorr = r.value("envelope_corr", 0.0);
    v.esr = r.value("esr", 0.0);
    v.latencySamples = r.value("latency_samples", 0L);
    v.verdict = r.value("verdict", "");
    v.reportPath = r.value("report_path", "");
    v.appliedEqDb = r.value("applied_eq_db", std::vector<double>{});
    p.verifications.push_back(v);
  }
  for (const auto& r : j.value("kemper_rigs", json::array()))
    p.kemperRigs.push_back({r.value("path", ""), r.value("original_path", ""), r.value("sha256", ""),
                            r.value("rig_name", ""), r.value("registered_at", "")});
  p.tags = j.value("tags", std::vector<std::string>{});
  p.notes = j.value("notes", "");
  return p;
}

ProfileLibrary::ProfileLibrary(std::string rootFolder)
: mRoot(std::move(rootFolder))
{
  fs::create_directories(mRoot);
}

ConversionProject ProfileLibrary::importNam(const std::string& namPath)
{
  NamModelInfo info = inspectNamFile(namPath); // throws if not a NAM model
  // Fail early if the inference engine cannot load it: never create a project we can't profile.
  {
    NamAmp probe(namPath);
    (void)probe;
  }
  ConversionProject p;
  p.name = info.displayName();
  p.id = makeId(p.name);
  p.createdAt = nowIso8601();
  p.folder = (fs::path(mRoot) / p.id).string();
  fs::create_directories(p.folder);
  p.namOriginalPath = fs::absolute(namPath).string();
  p.namCopyPath = (fs::path(p.folder) / ("source_" + fs::path(namPath).filename().string())).string();
  fs::copy_file(namPath, p.namCopyPath, fs::copy_options::overwrite_existing);
  p.namSha256 = sha256File(p.namCopyPath);
  if (p.namSha256 != info.sha256)
    throw std::runtime_error("Copy of " + namPath + " does not match the original (hash mismatch)");
  // keep the copy read-only so nothing in the app can alter it
  fs::permissions(p.namCopyPath, fs::perms::owner_write | fs::perms::group_write | fs::perms::others_write,
                  fs::perm_options::remove);
  info.path = p.namCopyPath;
  p.info = info;
  p.tags.push_back(info.inferredCategory());
  save(p);
  return p;
}

std::vector<ConversionProject> ProfileLibrary::importBatch(const std::vector<std::string>& paths,
                                                          std::vector<std::string>* errors)
{
  std::vector<ConversionProject> out;
  for (const auto& path : paths)
  {
    try
    {
      if (fs::is_directory(path))
      {
        for (const auto& e : fs::recursive_directory_iterator(path))
          if (e.is_regular_file() && e.path().extension() == ".nam")
          {
            try
            {
              out.push_back(importNam(e.path().string()));
            }
            catch (const std::exception& ex)
            {
              if (errors)
                errors->push_back(e.path().string() + ": " + ex.what());
            }
          }
      }
      else
        out.push_back(importNam(path));
    }
    catch (const std::exception& ex)
    {
      if (errors)
        errors->push_back(path + ": " + ex.what());
    }
  }
  return out;
}

std::vector<ConversionProject> ProfileLibrary::list() const
{
  std::vector<ConversionProject> out;
  if (!fs::exists(mRoot))
    return out;
  for (const auto& e : fs::directory_iterator(mRoot))
  {
    const auto pj = e.path() / "project.json";
    if (e.is_directory() && fs::exists(pj))
    {
      try
      {
        out.push_back(projectFromJson(readText(pj)));
      }
      catch (...)
      {
        // corrupt project files are skipped, not deleted
      }
    }
  }
  std::sort(out.begin(), out.end(), [](const auto& a, const auto& b) { return a.createdAt > b.createdAt; });
  return out;
}

ConversionProject ProfileLibrary::load(const std::string& id) const
{
  return projectFromJson(readText(fs::path(mRoot) / id / "project.json"));
}

void ProfileLibrary::save(const ConversionProject& p) const
{
  fs::create_directories(fs::path(mRoot) / p.id);
  writeTextAtomic(fs::path(mRoot) / p.id / "project.json", toJson(p));
}

void ProfileLibrary::remove(const std::string& id) const
{
  const fs::path folder = fs::path(mRoot) / id;
  if (id.empty() || id.find("..") != std::string::npos || !fs::exists(folder / "project.json"))
    throw std::runtime_error("Refusing to remove unknown project folder: " + folder.string());
  // the read-only NAM copy needs write permission back before removal on some platforms
  for (const auto& e : fs::recursive_directory_iterator(folder))
    if (e.is_regular_file())
      fs::permissions(e.path(), fs::perms::owner_write, fs::perm_options::add);
  fs::remove_all(folder);
}

KemperRigRecord ProfileLibrary::registerKemperRig(ConversionProject& p, const std::string& rigPath,
                                                  const std::string& rigName)
{
  const fs::path src(rigPath);
  std::string ext = src.extension().string();
  std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  if (ext != ".krig" && ext != ".kipr")
    throw std::runtime_error("Only Kemper rig files exported by Rig Manager (.krig, legacy .kipr) can be registered");
  if (!fs::exists(src) || fs::file_size(src) == 0)
    throw std::runtime_error("Kemper rig file is missing or empty: " + rigPath);
  KemperRigRecord r;
  r.originalPath = fs::absolute(src).string();
  const fs::path dir = fs::path(p.folder) / "kemper";
  fs::create_directories(dir);
  r.path = (dir / src.filename()).string();
  fs::copy_file(src, r.path, fs::copy_options::overwrite_existing);
  r.sha256 = sha256File(r.path);
  r.rigName = rigName.empty() ? src.stem().string() : rigName;
  r.registeredAt = nowIso8601();
  p.kemperRigs.push_back(r);
  p.stage = ProjectStage::Exported;
  save(p);
  return r;
}

bool ProfileLibrary::verifyIntegrity(const ConversionProject& p, std::string* message) const
{
  std::ostringstream o;
  bool ok = true;
  try
  {
    if (sha256File(p.namCopyPath) != p.namSha256)
    {
      ok = false;
      o << "Project copy of the NAM model has been modified. ";
    }
  }
  catch (const std::exception& e)
  {
    ok = false;
    o << e.what() << ". ";
  }
  if (fs::exists(p.namOriginalPath))
  {
    if (sha256File(p.namOriginalPath) != p.namSha256)
      o << "Original file on disk differs from the imported version (it was changed outside the app). ";
  }
  else
    o << "Original file no longer at " << p.namOriginalPath << " (project copy is intact). ";
  if (ok && o.str().empty())
    o << "Integrity OK.";
  if (message)
    *message = o.str();
  return ok;
}
} // namespace npb
