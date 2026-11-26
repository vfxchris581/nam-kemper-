#pragma once
// JSON and self-contained HTML reports for analysis, comparison and refinement.
#include <string>

#include "npb/Analysis.h"
#include "npb/Compare.h"
#include "npb/NamModel.h"
#include "npb/Refinement.h"

namespace npb
{
std::string analysisToJson(const AnalysisReport& r);
std::string comparisonToJson(const ComparisonReport& r);
std::string refinementToJson(const RefinementPlan& p);
std::string modelInfoToJson(const NamModelInfo& i);

struct VerificationReportInput
{
  std::string title;
  const NamModelInfo* model = nullptr;
  const AnalysisReport* analysisNam = nullptr;
  const AnalysisReport* analysisKemper = nullptr;
  const ComparisonReport* comparison = nullptr;
  const RefinementPlan* plan = nullptr;
  bool syntheticDi = false;
};
std::string verificationReportHtml(const VerificationReportInput& in);
} // namespace npb
