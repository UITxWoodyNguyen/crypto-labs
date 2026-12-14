cmake_minimum_required(VERSION 3.20)
project(Lab6PostQuantum VERSION 1.0.0 LANGUAGES CXX)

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

option(BUILD_TESTS "Build the Catch2 unit tests, KAT and formula-demo tests (ctest)" ON)
option(PQ_BUILD_TESTS "Alias for BUILD_TESTS" ${BUILD_TESTS})
option(PQ_BUILD_BENCH "Build pqbench (benchmark runner)" ON)
option(LAB6_WERROR "Treat warnings as errors (GCC/Clang)" ON)

# =============================================================================
# Dependencies (OpenSSL >= 3.5 for native ML-DSA / ML-KEM; no nlohmann_json)
# =============================================================================
find_package(Threads REQUIRED)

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
    if(CMAKE_CXX_COMPILER_ID STREQUAL "Clang" AND EXISTS "$ENV{HOME}/Desktop/nt219lib/openssl/clang")
      set(OPENSSL_ROOT_DIR "$ENV{HOME}/Desktop/nt219lib/openssl/clang" CACHE PATH "OpenSSL root dir")
    elseif(EXISTS "$ENV{HOME}/Desktop/nt219lib/openssl/gcc")
      set(OPENSSL_ROOT_DIR "$ENV{HOME}/Desktop/nt219lib/openssl/gcc" CACHE PATH "OpenSSL root dir")
    endif()
  endif()
endif()
find_package(OpenSSL REQUIRED)
if(OPENSSL_VERSION VERSION_LESS "3.5")
  message(FATAL_ERROR "OpenSSL >= 3.5 is required (native ML-DSA and ML-KEM), found ${OPENSSL_VERSION}")
endif()

# =============================================================================
# Build Info & Compiler Warnings
# =============================================================================
if(CMAKE_BUILD_TYPE)
  set(PQ_BUILD_TYPE_LABEL "${CMAKE_BUILD_TYPE}")
else()
  set(PQ_BUILD_TYPE_LABEL "multi-config")
endif()
configure_file(src/build_info.hpp.in "${CMAKE_CURRENT_BINARY_DIR}/generated/build_info.hpp" @ONLY)

function(pq_apply_options tgt)
  if(MSVC)
    target_compile_options(${tgt} PRIVATE /W4 /utf-8 /permissive- /EHsc)
    target_compile_definitions(${tgt} PRIVATE _CRT_SECURE_NO_WARNINGS)
  else()
    target_compile_options(${tgt} PRIVATE -Wall -Wextra -Wpedantic)
    if(LAB6_WERROR)
      target_compile_options(${tgt} PRIVATE -Werror)
    endif()
    if(NOT MINGW AND CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
      target_compile_options(${tgt} PRIVATE -fstack-protector-strong)
    endif()
  endif()
endfunction()

function(pq_copy_openssl_dlls tgt)
  if(WIN32 AND DEFINED OPENSSL_ROOT_DIR AND EXISTS "${OPENSSL_ROOT_DIR}/bin")
    file(GLOB PQ_OPENSSL_DLLS
      "${OPENSSL_ROOT_DIR}/bin/libcrypto-*.dll"
      "${OPENSSL_ROOT_DIR}/bin/libssl-*.dll"
    )
    if(PQ_OPENSSL_DLLS)
      add_custom_command(TARGET ${tgt} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
          ${PQ_OPENSSL_DLLS}
          "$<TARGET_FILE_DIR:${tgt}>"
        COMMENT "Copying OpenSSL runtime DLLs next to $<TARGET_FILE_NAME:${tgt}>"
      )
    endif()
  endif()
endfunction()

# =============================================================================
# Core Library
# =============================================================================
add_library(pq_core STATIC
  src/common.cpp
  src/encoding.cpp
  src/keys.cpp
  src/dsa.cpp
  src/kem.cpp
  src/cert.cpp
  src/kat.cpp
  src/formula_mlkem.cpp
  src/cli.cpp
)
target_include_directories(pq_core PUBLIC include PRIVATE src)
target_link_libraries(pq_core
  PUBLIC  OpenSSL::Crypto
  PRIVATE Threads::Threads
)
if(WIN32)
  target_link_libraries(pq_core PUBLIC ws2_32 crypt32)
endif()
pq_apply_options(pq_core)

# =============================================================================
# Executables
# =============================================================================
add_executable(pqtool src/main.cpp)
target_link_libraries(pqtool PRIVATE pq_core Threads::Threads)
if(WIN32)
  target_link_libraries(pqtool PRIVATE shell32)
endif()
pq_apply_options(pqtool)
pq_copy_openssl_dlls(pqtool)

if(PQ_BUILD_BENCH)
  add_executable(pqbench src/bench_main.cpp)
  target_include_directories(pqbench PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")
  target_link_libraries(pqbench PRIVATE pq_core Threads::Threads)
  if(WIN32)
    target_link_libraries(pqbench PRIVATE psapi)
  endif()
  if(MSVC)
    target_compile_definitions(pqbench PRIVATE
      PQ_BUILD_TYPE="$<CONFIG>"
      PQ_BUILD_FLAGS="$<IF:$<CONFIG:Debug>,/Zi /Ob0 /Od /RTC1 /W4 /utf-8 /permissive- /EHsc /MTd,/O2 /Ob2 /DNDEBUG /W4 /utf-8 /permissive- /EHsc /MT>"
    )
  else()
    string(STRIP "${CMAKE_CXX_FLAGS} ${CMAKE_CXX_FLAGS_RELEASE} -Wall -Wextra -Wpedantic" PQ_REL_FLAGS)
    string(STRIP "${CMAKE_CXX_FLAGS} ${CMAKE_CXX_FLAGS_DEBUG} -Wall -Wextra -Wpedantic" PQ_DBG_FLAGS)
    target_compile_definitions(pqbench PRIVATE
      PQ_BUILD_TYPE="$<IF:$<BOOL:$<CONFIG>>,$<CONFIG>,${CMAKE_BUILD_TYPE}>"
      PQ_BUILD_FLAGS="$<IF:$<CONFIG:Debug>,${PQ_DBG_FLAGS},${PQ_REL_FLAGS}>"
    )
  endif()
  pq_apply_options(pqbench)
  pq_copy_openssl_dlls(pqbench)
endif()

# =============================================================================
# Tests (Catch2 + KAT + Formula Demo)
# =============================================================================
if(BUILD_TESTS AND PQ_BUILD_TESTS)
  enable_testing()
  find_package(Catch2 3 QUIET)
  if(NOT Catch2_FOUND)
    message(STATUS "Catch2 v3 not installed - fetching v3.5.3")
    include(FetchContent)
    if(NOT DEFINED FETCHCONTENT_SOURCE_DIR_CATCH2 AND EXISTS "${CMAKE_SOURCE_DIR}/../lab5/build_windows_msvc/_deps/catch2-src/CMakeLists.txt")
      set(FETCHCONTENT_SOURCE_DIR_CATCH2 "${CMAKE_SOURCE_DIR}/../lab5/build_windows_msvc/_deps/catch2-src")
    elseif(NOT DEFINED FETCHCONTENT_SOURCE_DIR_CATCH2 AND EXISTS "${CMAKE_SOURCE_DIR}/../lab4/build_windows_msvc/_deps/catch2-src/CMakeLists.txt")
      set(FETCHCONTENT_SOURCE_DIR_CATCH2 "${CMAKE_SOURCE_DIR}/../lab4/build_windows_msvc/_deps/catch2-src")
    endif()
    FetchContent_Declare(Catch2
      URL https://github.com/catchorg/Catch2/archive/refs/tags/v3.5.3.tar.gz
      DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    )
    FetchContent_MakeAvailable(Catch2)
  endif()

  add_executable(pq_tests tests/test_pq.cpp)
  target_link_libraries(pq_tests PRIVATE pq_core Catch2::Catch2WithMain)
  target_compile_definitions(pq_tests PRIVATE PQ_KAT_PATH="${CMAKE_CURRENT_SOURCE_DIR}/kat/vectors.json")
  pq_apply_options(pq_tests)
  if(CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
    target_compile_options(pq_tests PRIVATE -Wno-c2y-extensions)
  endif()
  pq_copy_openssl_dlls(pq_tests)

  add_test(NAME pq_tests COMMAND pq_tests)
  set_tests_properties(pq_tests PROPERTIES TIMEOUT 900)

  add_test(NAME pqtool_kat
    COMMAND $<TARGET_FILE:pqtool> --kat "${CMAKE_CURRENT_SOURCE_DIR}/kat/vectors.json"
  )
  add_test(NAME pqtool_formula_demo
    COMMAND $<TARGET_FILE:pqtool> formula-demo
  )
endif()

install(TARGETS pqtool RUNTIME DESTINATION bin)
if(PQ_BUILD_BENCH)
  install(TARGETS pqbench RUNTIME DESTINATION bin)
endif()
