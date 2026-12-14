// Strict (fail-closed) hex / base64 codecs, UTF-8 validation and binary-safe file I/O.
#pragma once
#include <string>

#include "pq/common.hpp"

namespace pq {

using namespace std;

string to_hex(const Bytes& b);
Bytes from_hex(const string& s);        // throws PqError(Usage) on any malformed input
string to_base64(const Bytes& b);
Bytes from_base64(const string& s);     // throws PqError(Usage) on any malformed input

bool is_valid_utf8(const string& s);    // rejects overlongs, surrogates, > U+10FFFF

Bytes read_file(const string& path, size_t max_bytes = (size_t{1} << 31));
// private_file=true -> created with mode 0600 on POSIX. overwrite=false -> refuse to clobber.
void write_file(const string& path, const Bytes& data, bool private_file = false, bool overwrite = true);

}  // namespace pq
