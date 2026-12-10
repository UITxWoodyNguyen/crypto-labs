// Strict (fail-closed) hex / base64 codecs, UTF-8 validation and binary-safe file I/O.
#pragma once
#include <string>

#include "sig/common.hpp"

namespace sig {

std::string to_hex(const Bytes& b);
Bytes from_hex(const std::string& s);        // throws SigError(Usage) on any malformed input
std::string to_base64(const Bytes& b);
Bytes from_base64(const std::string& s);     // throws SigError(Usage) on any malformed input

bool is_valid_utf8(const std::string& s);    // rejects overlongs, surrogates, > U+10FFFF

Bytes read_file(const std::string& path, std::size_t max_bytes = (std::size_t{1} << 31));
// private_file=true -> created with mode 0600 on POSIX. overwrite=false -> refuse to clobber.
void write_file(const std::string& path, const Bytes& data, bool private_file = false, bool overwrite = true);

}  // namespace sig
