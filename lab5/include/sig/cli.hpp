// sigtool command-line front end. Kept in the library so unit tests can drive it in-process.
#pragma once
#include <iosfwd>
#include <string>
#include <vector>

namespace sig {

// args exclude argv[0]. Returns the process exit code (see sig::ExitCode).
int run_cli(const std::vector<std::string>& args, std::ostream& out, std::ostream& err);

std::string usage_text();

}  // namespace sig
