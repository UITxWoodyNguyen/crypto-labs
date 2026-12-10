// Crypto++ headers may live directly under include/ (<eccrypto.h>, e.g. Windows source/prebuilt),
// under <cryptopp/...> (upstream, vcpkg, MSYS2, libcryptopp-dev), or <crypto++/...> (Ubuntu/Debian apt).
#pragma once
#if __has_include(<eccrypto.h>)
#  include <asn.h>
#  include <cryptlib.h>
#  include <eccrypto.h>
#  include <filters.h>
#  include <hmac.h>
#  include <integer.h>
#  include <oids.h>
#  include <osrng.h>
#  include <sha.h>
#elif __has_include(<cryptopp/eccrypto.h>)
#  include <cryptopp/asn.h>
#  include <cryptopp/cryptlib.h>
#  include <cryptopp/eccrypto.h>
#  include <cryptopp/filters.h>
#  include <cryptopp/hmac.h>
#  include <cryptopp/integer.h>
#  include <cryptopp/oids.h>
#  include <cryptopp/osrng.h>
#  include <cryptopp/sha.h>
#else
#  include <crypto++/asn.h>
#  include <crypto++/cryptlib.h>
#  include <crypto++/eccrypto.h>
#  include <crypto++/filters.h>
#  include <crypto++/hmac.h>
#  include <crypto++/integer.h>
#  include <crypto++/oids.h>
#  include <crypto++/osrng.h>
#  include <crypto++/sha.h>
#endif

static_assert(CRYPTOPP_VERSION >= 800, "Crypto++ >= 8.0 is required (ECDSA_RFC6979)");
