// Known-answer-test runner: PASS/FAIL per vector + summary. JSON schema documented in kat/vectors.json.
#pragma once
#include <iosfwd>
#include <string>

namespace sig {

struct KatSummary {
  int total = 0;
  int passed = 0;
  int failed = 0;
};

// Throws SigError(Io) when the file is missing and SigError(Usage) when the JSON is malformed.
KatSummary run_kat(const std::string& path, std::ostream& out, bool verbose);

}  // namespace sig
