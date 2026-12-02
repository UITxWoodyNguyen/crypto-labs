#pragma once
#include <iostream>
#include <cstdint>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <vector>

using namespace std;

namespace lab4 {

enum ExitCode : int {
    EXIT_OK = 0,
    EXIT_USAGE = 1,   // bad CLI arguments / unsupported parameter
    EXIT_IO = 2,      // file I/O error
    EXIT_VERIFY = 3,  // verification failed / not verifiable (fail closed)
    EXIT_CRYPTO = 4,  // KAT mismatch / internal crypto failure
};

struct Error : runtime_error {
    int code;
    Error(int code, const string& msg) : runtime_error(msg), code(code) {}
};

using Bytes = vector<uint8_t>;

string to_hex (const uint8_t* p, size_t n);
inline string to_hex (const Bytes& b) { return to_hex(b.data(), b.size()); }
Bytes from_hex (const string& s);
string to_base64 (const Bytes& b);
string encode_bytes (const Bytes& b, const string& encoding);

Bytes read_file (const string& path, size_t max_bytes = (size_t)1 << 30);
void write_file (const string& path, const Bytes& data);
void write_text_file (const string& path, const string& text);
uint64_t file_size (const string& path);

inline filesystem::path u8path_of (const string& path) {
    return filesystem::u8path(path);
}

double process_cpu_seconds();

} // end of namespace lab4