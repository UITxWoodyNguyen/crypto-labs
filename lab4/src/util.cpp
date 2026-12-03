#include "util.hpp"

#include <climits>
#include <fstream>
#include <openssl/evp.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#else
#include <time.h>
#endif

using namespace std;

namespace lab4 {

string to_hex (const uint8_t* p, size_t n) {
    static const char hex[] = "0123456789abcdef";
    string s;
    s.reserve(n * 2);
    for (size_t i = 0; i < n; ++i) {
        s.push_back(hex[p[i] >> 4]);
        s.push_back(hex[p[i] & 0x0f]);
    }
    return s;
}

static int hexval (char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

Bytes from_hex (const string& s) {
    if (s.size() % 2 != 0) throw Error(EXIT_USAGE, "from_hex: odd length");
    Bytes b;
    b.reserve(s.size() / 2);
    for (size_t i = 0; i < s.size(); i += 2) {
        int hi = hexval(s[i]);
        int lo = hexval(s[i + 1]);
        if (hi < 0 || lo < 0) throw Error(EXIT_USAGE, "from_hex: invalid hex digit");
        b.push_back(static_cast<uint8_t>((hi << 4) | lo));
    }
    return b;
}

string to_base64 (const Bytes& b) {
    if (b.empty()) return {};

    const size_t max_input = static_cast<size_t>(INT_MAX / 4) * 3;
    if (b.size() > max_input)
        throw Error(EXIT_USAGE, "to_base64: input is too large");

    const size_t encoded_capacity = ((b.size() + 2) / 3) * 4 + 1;
    string encoded(encoded_capacity, '\0');
    const int encoded_length = EVP_EncodeBlock(
        reinterpret_cast<unsigned char*>(&encoded[0]), b.data(), static_cast<int>(b.size()));
    if (encoded_length < 0) throw Error(EXIT_CRYPTO, "to_base64: encoding failed");
    encoded.resize(static_cast<size_t>(encoded_length));
    return encoded;
}   

string encode_bytes (const Bytes& b, const string& encoding) {
    if (encoding == "hex") return to_hex(b);
    if (encoding == "base64") return to_base64(b);
    if (encoding == "raw") return string(b.begin(), b.end());
    throw Error(EXIT_USAGE, "unsupported encoding: " + encoding);
}

uint64_t file_size (const string& path) {
    ifstream f(u8path_of(path), ios::binary | ios::ate);
    if (!f) throw Error(EXIT_IO, "file_size: cannot open file: " + path);
    auto pos = f.tellg();
    if (pos < 0) throw Error(EXIT_IO, "file_size: cannot determine file size: " + path);
    return static_cast<uint64_t>(pos);
}

Bytes read_file (const string& path, size_t max_bytes) {
    ifstream f(u8path_of(path), ios::binary);
    if (!f) throw Error(EXIT_IO, "read_file: cannot open file: " + path);
    f.seekg(0, ios::end);
    auto pos = f.tellg();
    if (pos < 0) throw Error(EXIT_IO, "read_file: cannot determine file size: " + path);
    size_t size = static_cast<size_t>(pos);
    if (size > max_bytes) throw Error(EXIT_IO, "read_file: file too large: " + path);
    Bytes data(size);
    f.seekg(0, ios::beg);
    f.read(reinterpret_cast<char*>(data.data()), size);
    if (!f) throw Error(EXIT_IO, "read_file: error reading file: " + path);
    return data;
}

void write_file (const string& path, const Bytes& data) {
    ofstream f(u8path_of(path), ios::binary);
    if (!f) throw Error(EXIT_IO, "write_file: cannot open file: " + path);
    f.write(reinterpret_cast<const char*>(data.data()), data.size());
    if (!f) throw Error(EXIT_IO, "write_file: error writing file: " + path);
    f.close();
}

void write_text_file (const string& path, const string& text) {
    write_file(path, Bytes(text.begin(), text.end()));
}

double process_cpu_seconds() {
    #ifdef _WIN32
    FILETIME c, e, k, u;
    if (!GetProcessTimes(GetCurrentProcess(), &c, &e, &k, &u)) return 0.0;
    auto to_s = [](const FILETIME& f) {
        ULARGE_INTEGER v; v.LowPart = f.dwLowDateTime; v.HighPart = f.dwHighDateTime;
        return static_cast<double>(v.QuadPart) * 1e-7;  // 100 ns units
    };
    return to_s(k) + to_s(u);
    
    #else
    timespec ts;
    if (clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &ts) != 0) return 0.0;
    return static_cast<double>(ts.tv_sec) + static_cast<double>(ts.tv_nsec) * 1e-9;
    #endif
}

} // end of namespace lab4