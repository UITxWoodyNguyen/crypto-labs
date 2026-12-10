# Locates Crypto++ and provides the imported target CryptoPP::CryptoPP.
#  1. vcpkg / upstream cryptopp-cmake config package (cryptopp::cryptopp)
#  2. plain header + library search (Debian/Ubuntu libcrypto++-dev or libcryptopp-dev, MSYS2, manual builds)
# Hint variable / environment variable: CRYPTOPP_ROOT
include(FindPackageHandleStandardArgs)

if(TARGET CryptoPP::CryptoPP)
  set(CryptoPPLib_FOUND TRUE)
  return()
endif()

find_package(cryptopp CONFIG QUIET)
set(_sig_cpp_target "")
foreach(_t cryptopp::cryptopp cryptopp::cryptopp-static cryptopp::cryptopp-shared cryptopp-static cryptopp-shared)
  if(TARGET ${_t})
    set(_sig_cpp_target ${_t})
    break()
  endif()
endforeach()

if(_sig_cpp_target)
  add_library(CryptoPP::CryptoPP INTERFACE IMPORTED)
  target_link_libraries(CryptoPP::CryptoPP INTERFACE ${_sig_cpp_target})
  set(CryptoPPLib_FOUND TRUE)
  message(STATUS "Crypto++ found via CMake config package (${_sig_cpp_target})")
  return()
endif()

find_path(CRYPTOPP_INCLUDE_DIR
  NAMES cryptopp/eccrypto.h crypto++/eccrypto.h
  HINTS ${CRYPTOPP_ROOT} $ENV{CRYPTOPP_ROOT}
  PATH_SUFFIXES include)
find_library(CRYPTOPP_LIBRARY
  NAMES cryptopp crypto++ cryptlib cryptopp-static
  HINTS ${CRYPTOPP_ROOT} $ENV{CRYPTOPP_ROOT}
  PATH_SUFFIXES lib lib64)

find_package_handle_standard_args(CryptoPPLib REQUIRED_VARS CRYPTOPP_INCLUDE_DIR CRYPTOPP_LIBRARY)

if(CryptoPPLib_FOUND AND NOT TARGET CryptoPP::CryptoPP)
  add_library(CryptoPP::CryptoPP UNKNOWN IMPORTED)
  set_target_properties(CryptoPP::CryptoPP PROPERTIES
    IMPORTED_LOCATION "${CRYPTOPP_LIBRARY}"
    INTERFACE_INCLUDE_DIRECTORIES "${CRYPTOPP_INCLUDE_DIR}")
endif()
mark_as_advanced(CRYPTOPP_INCLUDE_DIR CRYPTOPP_LIBRARY)
