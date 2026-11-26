#pragma once
// Conversion projects and the profile library. One project per imported NAM model.
// The original .nam file is never modified: a verified copy is kept inside the project.
// Kemper rig files are only ever *registered* (exported by Rig Manager / the PROFILER) —
// this application never writes or fabricates Kemper file formats.
#include <optional>
#include <string>
#include <vector>

#include "npb/Calibration.h"
#include "npb/NamModel.h"

namespace npb
{
enum class ProjectStage
{
  Imported,
  Analyzed,
  Calibrated,
  Profiled,  // user confirmed the Kemper finished profiling through the bridge
  Refined,
  Verified,  // A/B measurement against a Kemper re-amp exists
  Exported   // a Kemper rig file exported by Rig Manager has been registered
};
const char* toString(ProjectStage s);
ProjectStage stageFromString(const std::string& s);

enum class CabinetMode
{
  Unknown,
  IncludedInCapture, // NAM capture already contains cab + mic -> Studio Profile directly
  BridgeIr,          // amp-only capture: bridge applies a cab IR -> Studio Profile (+ optional DAP)
  DirectAmp          // amp-only capture: DI Profile (OS 14+) or Direct Amp Profile (older OS)
};
const char* toString(CabinetMode m);
CabinetMode cabinetModeFromString(const std::string& s);

struct VerificationRecord
{
  std::string timestamp;
  std::string diFile;          // DI used for the A/B
  std::string kemperRecording; // re-amp captured from the Kemper
  double bandMeanAbsDb = 0, bandMaxAbsDb = 0, envelopeCorr = 0, esr = 0;
  long latencySamples = 0;
  std::string verdict;
  std::string reportPath;      // HTML/JSON report in the project folder
  std::vector<double> appliedEqDb; // refinement EQ in place when recorded (empty = none)
};

struct KemperRigRecord
{
  std::string path;     // inside the project folder (copied)
  std::string originalPath;
  std::string sha256;
  std::string rigName;
  std::string registeredAt;
};

struct ConversionProject
{
  std::string id;
  std::string name;
  std::string createdAt;
  std::string folder;          // absolute project folder
  std::string namOriginalPath;
  std::string namCopyPath;
  std::string namSha256;
  NamModelInfo info;
  std::optional<double> userInputLevelDbu; // when the NAM file lacks calibration
  CabinetMode cabinet = CabinetMode::Unknown;
  std::string cabIrPath;
  InterfaceCalibration interface;
  double inputGainDb = 0, outputGainDb = 0;
  ProjectStage stage = ProjectStage::Imported;
  std::vector<VerificationRecord> verifications;
  std::vector<KemperRigRecord> kemperRigs;
  std::vector<std::string> tags;
  std::string notes;
};

class ProfileLibrary
{
public:
  explicit ProfileLibrary(std::string rootFolder);
  const std::string& root() const { return mRoot; }

  // Imports a .nam (inspects, hashes, copies). Throws on invalid model.
  ConversionProject importNam(const std::string& namPath);
  std::vector<ConversionProject> importBatch(const std::vector<std::string>& paths, std::vector<std::string>* errors);

  std::vector<ConversionProject> list() const;
  ConversionProject load(const std::string& id) const;
  void save(const ConversionProject& p) const;
  void remove(const std::string& id) const; // deletes the project folder (never the original .nam)

  // Registers a .krig/.kipr exported from Kemper Rig Manager. Validates extension and
  // non-empty content, copies into the project, marks stage Exported.
  KemperRigRecord registerKemperRig(ConversionProject& p, const std::string& rigPath, const std::string& rigName);

  // Re-hash the project copy and the original to detect modification.
  bool verifyIntegrity(const ConversionProject& p, std::string* message) const;

private:
  std::string mRoot;
};

std::string nowIso8601();
std::string toJson(const ConversionProject& p);
ConversionProject projectFromJson(const std::string& json);
} // namespace npb
