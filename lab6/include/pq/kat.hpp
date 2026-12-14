// Known-answer-test runner (JSON). Types: mlkem-keygen, mlkem-encaps, mlkem-decaps, mldsa-keygen, mldsa-sign, mldsa-verify.
#pragma once
#include <iosfwd>
#include <string>

namespace pq {

using namespace std;

struct KatSummary {
  int total = 0, passed = 0, failed = 0;
};

KatSummary run_kat(const string& path, ostream& out, bool verbose);

}  // namespace pq
