#pragma once
#include <iosfwd>
#include <string>

namespace lab4 {

struct KatSummary {
    int total = 0;
    int passed = 0;
    int failed = 0;

    bool all_passed() const { return total > 0 && failed == 0; }
};

KatSummary run_kat_file(const std::string& path, std::ostream& out, bool verbose = false);

} // end of namespace lab4