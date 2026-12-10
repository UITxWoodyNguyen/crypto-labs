cmake_minimum_required(VERSION 3.20)
project(Lab5Signatures VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release)
endif()

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# =============================================================================
# Platform & Compiler Detection
# =============================================================================
if(WIN32)
  set(PLATFORM_NAME "windows")
else()
  set(PLATFORM_NAME "ubuntu")
endif()

if(MSVC)
  set(COMPILER_NAME "msvc")
  set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
elseif(CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
  set(COMPILER_NAME "clang")
else()
  set(COMPILER_NAME "gcc")
endif()

message(STATUS "Platform: ${PLATFORM_NAME}, Compiler: ${COMPILER_NAME}")
message(STATUS "Suggested build dir: ${CMAKE_SOURCE_DIR}/build_${PLATFORM_NAME}_${COMPILER_NAME}/")

option(BUILD_TESTS "Build the Catch2 unit tests, KAT and CLI tests (ctest)" ON)
option(SIG_BUILD_TESTS "Alias for BUILD_TESTS" ${BUILD_TESTS})
option(SIG_BUILD_BENCH "Build sigbench (benchmark runner)" ON)
option(LAB5_WERROR "Treat warnings as errors (GCC/Clang)" ON)

# Shared repo CMake modules first; keep local lab5/cmake as standalone fallback.
if(EXISTS "${CMAKE_SOURCE_DIR}/../cmake")
  list(APPEND CMAKE_MODULE_PATH "${CMAKE_SOURCE_DIR}/../cmake")
endif()
list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")

# =============================================================================
# Dependencies
# =============================================================================
find_package(Threads REQUIRED)

# --- OpenSSL (>= 3.0; do NOT constrain to 3.0 exact major so OpenSSL 4.x also matches) ---
if(NOT DEFINED OPENSSL_ROOT_DIR OR "${OPENSSL_ROOT_DIR}" STREQUAL "")
  if(WIN32)
    if(MSVC)
      set(OPENSSL_ROOT_DIR "D:/UIT/NT219/libs/openssl/msvc" CACHE PATH "OpenSSL root dir")
    elseif(CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
      set(OPENSSL_ROOT_DIR "D:/UIT/NT219/libs/openssl/clang" CACHE PATH "OpenSSL root dir")
    else()
      set(OPENSSL_ROOT_DIR "D:/UIT/NT219/libs/openssl/gcc" CACHE PATH "OpenSSL root dir")
    endif()
  else()
    if(CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
      set(OPENSSL_ROOT_DIR "$ENV{HOME}/Desktop/nt219lib/openssl/clang" CACHE PATH "OpenSSL root dir")
    else()
      set(OPENSSL_ROOT_DIR "$ENV{HOME}/Desktop/nt219lib/openssl/gcc" CACHE PATH "OpenSSL root dir")
    endif()
  endif()
endif()
find_package(OpenSSL REQUIRED)
if(OPENSSL_VERSION VERSION_LESS "3.0")
  message(FATAL_ERROR "OpenSSL >= 3.0 is required (EVP_PKEY_Q_keygen / provider API), found ${OPENSSL_VERSION}")
endif()

# --- Crypto++ (>= 8.0) ---
if(NOT WIN32)
  find_path(CryptoPP_INCLUDE_DIR
    NAMES aes.h cryptopp/aes.h crypto++/aes.h
    HINTS
      "$ENV{HOME}/Desktop/nt219lib/cryptopp/include"
      /usr/include/crypto++
      /usr/local/include/crypto++
      /usr/include
  )
  find_library(CryptoPP_LIBRARY
    NAMES cryptopp crypto++
    HINTS
      "$ENV{HOME}/Desktop/nt219lib/cryptopp/${COMPILER_NAME}/lib"
      "/usr/lib/${CMAKE_LIBRARY_ARCHITECTURE}"
      /usr/lib
      /usr/lib64
      /usr/local/lib
  )
endif()
find_package(CryptoPP QUIET)
if(NOT CryptoPP_FOUND)
  find_package(CryptoPPLib REQUIRED)
endif()

# --- nlohmann_json ---
find_package(nlohmann_json 3.9 QUIET)
if(NOT nlohmann_json_FOUND)
  message(STATUS "nlohmann_json not installed - fetching v3.11.3")
  include(FetchContent)
  FetchContent_Declare(json
    URL https://github.com/nlohmann/json/releases/download/v3.11.3/json.tar.xz
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
  )
  FetchContent_MakeAvailable(json)
endif()

# =============================================================================
# Build Info & Compiler Warnings
# =============================================================================
if(CMAKE_BUILD_TYPE)
  set(SIG_BUILD_TYPE_LABEL "${CMAKE_BUILD_TYPE}")
else()
  set(SIG_BUILD_TYPE_LABEL "multi-config")
endif()
configure_file(src/build_info.hpp.in "${CMAKE_CURRENT_BINARY_DIR}/generated/build_info.hpp" @ONLY)

function(sig_apply_options tgt)
  if(MSVC)
    target_compile_options(${tgt} PRIVATE /W4 /utf-8 /permissive- /EHsc)
    target_compile_definitions(${tgt} PRIVATE _CRT_SECURE_NO_WARNINGS)
  else()
    target_compile_options(${tgt} PRIVATE -Wall -Wextra -Wpedantic)
    if(LAB5_WERROR)
      target_compile_options(${tgt} PRIVATE -Werror)
    endif()
    if(NOT MINGW AND CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
      target_compile_options(${tgt} PRIVATE -fstack-protector-strong)
    endif()
  endif()
endfunction()

# =============================================================================
# Core Library
# =============================================================================
add_library(sig_core STATIC
  src/common.cpp
  src/encoding.cpp
  src/keys.cpp
  src/signer.cpp
  src/formula.cpp
  src/kat.cpp
  src/cli.cpp
)
target_include_directories(sig_core PUBLIC include PRIVATE src)
target_link_libraries(sig_core
  PUBLIC  OpenSSL::Crypto nlohmann_json::nlohmann_json
  PRIVATE CryptoPP::CryptoPP Threads::Threads
)
if(WIN32)
  target_link_libraries(sig_core PUBLIC ws2_32 crypt32)
endif()
sig_apply_options(sig_core)

# =============================================================================
# Executables
# =============================================================================
add_executable(sigtool src/main.cpp)
target_link_libraries(sigtool PRIVATE sig_core Threads::Threads)
if(WIN32)
  target_link_libraries(sigtool PRIVATE shell32)
endif()
sig_apply_options(sigtool)

if(SIG_BUILD_BENCH)
  add_executable(sigbench src/bench_main.cpp)
  target_include_directories(sigbench PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")
  target_link_libraries(sigbench PRIVATE sig_core Threads::Threads)
  if(WIN32)
    target_link_libraries(sigbench PRIVATE psapi)
  endif()
  if(MSVC)
    target_compile_definitions(sigbench PRIVATE
      SIG_BUILD_TYPE="$<CONFIG>"
      SIG_BUILD_FLAGS="$<IF:$<CONFIG:Debug>,/Zi /Ob0 /Od /RTC1 /W4 /utf-8 /permissive- /EHsc /MTd,/O2 /Ob2 /DNDEBUG /W4 /utf-8 /permissive- /EHsc /MT>"
    )
  else()
    string(STRIP "${CMAKE_CXX_FLAGS} ${CMAKE_CXX_FLAGS_RELEASE} -Wall -Wextra -Wpedantic" SIG_REL_FLAGS)
    string(STRIP "${CMAKE_CXX_FLAGS} ${CMAKE_CXX_FLAGS_DEBUG} -Wall -Wextra -Wpedantic" SIG_DBG_FLAGS)
    target_compile_definitions(sigbench PRIVATE
      SIG_BUILD_TYPE="$<IF:$<BOOL:$<CONFIG>>,$<CONFIG>,${CMAKE_BUILD_TYPE}>"
      SIG_BUILD_FLAGS="$<IF:$<CONFIG:Debug>,${SIG_DBG_FLAGS},${SIG_REL_FLAGS}>"
    )
  endif()
  sig_apply_options(sigbench)
endif()

# =============================================================================
# Tests (Catch2 + KAT + CLI End-to-End)
# =============================================================================
if(BUILD_TESTS AND SIG_BUILD_TESTS)
  enable_testing()
  find_package(Catch2 3 QUIET)
  if(NOT Catch2_FOUND)
    message(STATUS "Catch2 v3 not installed - fetching v3.5.3")
    include(FetchContent)
    if(NOT DEFINED FETCHCONTENT_SOURCE_DIR_CATCH2 AND EXISTS "${CMAKE_SOURCE_DIR}/../lab4/build_windows_msvc/_deps/catch2-src/CMakeLists.txt")
      set(FETCHCONTENT_SOURCE_DIR_CATCH2 "${CMAKE_SOURCE_DIR}/../lab4/build_windows_msvc/_deps/catch2-src")
    endif()
    FetchContent_Declare(Catch2
      URL https://github.com/catchorg/Catch2/archive/refs/tags/v3.5.3.tar.gz
      DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    )
    FetchContent_MakeAvailable(Catch2)
  endif()

  set(SKIP_TESTS_FOR_CLANG_WINDOWS FALSE)
  if(WIN32 AND CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
    set(SKIP_TESTS_FOR_CLANG_WINDOWS TRUE)
    message(WARNING "Windows Clang: Skipping Catch2 unit_tests, KAT, and CLI e2e tests due to ABI incompatibility with prebuilt Windows-Clang Crypto++")
  endif()

  if(NOT SKIP_TESTS_FOR_CLANG_WINDOWS)
    add_executable(sig_tests tests/test_signatures.cpp)
    target_link_libraries(sig_tests PRIVATE sig_core Catch2::Catch2WithMain)
    target_compile_definitions(sig_tests PRIVATE SIG_KAT_PATH="${CMAKE_CURRENT_SOURCE_DIR}/kat/vectors.json")
    if(CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
      target_compile_options(sig_tests PRIVATE -Wno-c2y-extensions)
    endif()
    sig_apply_options(sig_tests)
    add_test(NAME sig_tests COMMAND sig_tests)
    set_tests_properties(sig_tests PROPERTIES TIMEOUT 900)

    add_test(NAME sigtool_kat
      COMMAND $<TARGET_FILE:sigtool> --kat "${CMAKE_CURRENT_SOURCE_DIR}/kat/vectors.json"
    )

    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/cli_e2e.cmake")
      add_test(NAME sigtool_cli_e2e
        COMMAND ${CMAKE_COMMAND}
          -DTOOL=$<TARGET_FILE:sigtool>
          -DWORK=${CMAKE_CURRENT_BINARY_DIR}/cli_e2e_work
          -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/cli_e2e.cmake
      )
    endif()
  endif()
endif()

install(TARGETS sigtool RUNTIME DESTINATION bin)
if(SIG_BUILD_BENCH)
  install(TARGETS sigbench RUNTIME DESTINATION bin)
endif()
