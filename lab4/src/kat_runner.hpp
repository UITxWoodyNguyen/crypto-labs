#pragma once
#include <iostream>
#include <iosfwd>
#include <string>

using namespace std;

namespace lab4 {

struct KatSummary {
    int total = 0;
    int passed = 0;
    int failed = 0;

    bool all_passed() const { return total == passed; }
};  

KatSummary run_kat(const string& path, ostream& out, bool verbose = false);

} // end of namespace lab4