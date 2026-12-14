#pragma once
#include <iosfwd>
#include <string>
#include <vector>

namespace pq {
using namespace std;
int run_cli(const vector<string>& args, ostream& out, ostream& err);  // args exclude argv[0]
string usage_text();
}  // namespace pq
