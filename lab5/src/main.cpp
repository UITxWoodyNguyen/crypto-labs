#include <iostream>
#include <string>
#include <vector>

#include "sig/cli.hpp"

#if defined(_WIN32)
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  ifndef NOMINMAX
#    define NOMINMAX
#  endif
#  include <windows.h>
#  include <shellapi.h>
// Re-read the command line as UTF-16 and convert to UTF-8 so --text / paths are UTF-8 on Windows.
static std::vector<std::string> utf8_args() {
  int n = 0;
  LPWSTR* w = CommandLineToArgvW(GetCommandLineW(), &n);
  std::vector<std::string> out;
  if (!w) return out;
  for (int i = 1; i < n; ++i) {
    const int len = WideCharToMultiByte(CP_UTF8, 0, w[i], -1, nullptr, 0, nullptr, nullptr);
    std::string s(len > 0 ? static_cast<std::size_t>(len - 1) : 0, '\0');
    if (len > 1) WideCharToMultiByte(CP_UTF8, 0, w[i], -1, &s[0], len, nullptr, nullptr);
    out.push_back(s);
  }
  LocalFree(w);
  return out;
}
int main() {
  SetConsoleOutputCP(CP_UTF8);
  return sig::run_cli(utf8_args(), std::cout, std::cerr);
}
#else
int main(int argc, char** argv) {
  std::vector<std::string> args(argv + 1, argv + argc);
  return sig::run_cli(args, std::cout, std::cerr);
}
#endif
