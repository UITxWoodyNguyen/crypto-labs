cmake_minimum_required(VERSION 3.20)
project(lab4_hash_pki LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release)
endif()

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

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

list(APPEND CMAKE_MODULE_PATH "${CMAKE_SOURCE_DIR}/../cmake")

# Lab 4: Hash & PKI (needs both Crypto++ and OpenSSL)
if(NOT WIN32)
    find_path(CryptoPP_INCLUDE_DIR
        NAMES aes.h
        HINTS
            "$ENV{HOME}/Desktop/nt219lib/cryptopp/include"
            /usr/include/crypto++
            /usr/local/include/crypto++
    )
    find_library(CryptoPP_LIBRARY
        NAMES cryptopp
        HINTS
            "$ENV{HOME}/Desktop/nt219lib/cryptopp/gcc/lib"
            "/usr/lib/${CMAKE_LIBRARY_ARCHITECTURE}"
            /usr/lib
            /usr/lib64
            /usr/local/lib
    )
endif()
find_package(CryptoPP REQUIRED)

if(WIN32)
    if(MSVC)
        set(OPENSSL_ROOT_DIR "D:/UIT/NT219/libs/openssl/msvc" CACHE PATH "OpenSSL root dir" FORCE)
    elseif(CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
        set(OPENSSL_ROOT_DIR "D:/UIT/NT219/libs/openssl/clang" CACHE PATH "OpenSSL root dir" FORCE)
    else()
        set(OPENSSL_ROOT_DIR "D:/UIT/NT219/libs/openssl/gcc" CACHE PATH "OpenSSL root dir" FORCE)
    endif()
else()
    if(CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
        set(OPENSSL_ROOT_DIR "$ENV{HOME}/Desktop/nt219lib/openssl/clang" CACHE PATH "OpenSSL root dir" FORCE)
    else()
        set(OPENSSL_ROOT_DIR "$ENV{HOME}/Desktop/nt219lib/openssl/gcc" CACHE PATH "OpenSSL root dir" FORCE)
    endif()
endif()

find_package(OpenSSL REQUIRED)
find_package(Threads REQUIRED)

option(LAB4_WERROR "Treat warnings as errors (GCC/Clang)" ON)
function(lab4_set_warnings target)
    if(MSVC)
        target_compile_options(${target} PRIVATE /W4 /permissive- /utf-8)
    else()
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
        if(LAB4_WERROR)
            target_compile_options(${target} PRIVATE -Werror)
        endif()
    endif()
endfunction()

add_library(lab4_core STATIC
    src/hash_engine.cpp
    src/kat_runner.cpp
    src/util.cpp
    src/x509_parser.cpp
)
target_include_directories(lab4_core PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/src>
)
target_link_libraries(lab4_core PUBLIC
    CryptoPP::CryptoPP
    OpenSSL::Crypto
    OpenSSL::SSL
    Threads::Threads
)
if(WIN32)
    target_link_libraries(lab4_core PUBLIC ws2_32 crypt32)
endif()
lab4_set_warnings(lab4_core)

add_executable(hashtool src/main.cpp)
target_link_libraries(hashtool PRIVATE lab4_core)
if(WIN32)
    target_link_libraries(hashtool PRIVATE shell32)
endif()
lab4_set_warnings(hashtool)

add_executable(length_extension_demo
    attacks/length_extension/length_extension_demo.cpp
)
target_include_directories(length_extension_demo PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/attacks/length_extension"
)
target_link_libraries(length_extension_demo PRIVATE OpenSSL::Crypto)
if(WIN32)
    target_link_libraries(length_extension_demo PRIVATE ws2_32 crypt32)
endif()
lab4_set_warnings(length_extension_demo)

option(BUILD_TESTS "Build unit tests" ON)
if(BUILD_TESTS)
    enable_testing()
    find_package(Catch2 3 QUIET)
    if(NOT Catch2_FOUND)
        include(FetchContent)
        FetchContent_Declare(Catch2
            GIT_REPOSITORY https://github.com/catchorg/Catch2.git
            GIT_TAG v3.5.3
        )
        FetchContent_MakeAvailable(Catch2)
    endif()

    add_executable(lab4_tests
        tests/test_json.cpp
        tests/test_main.cpp
    )
    target_include_directories(lab4_tests PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/attacks/length_extension"
    )
    target_link_libraries(lab4_tests PRIVATE
        lab4_core
        Catch2::Catch2WithMain
        OpenSSL::Crypto
    )
    target_compile_definitions(lab4_tests PRIVATE
        LAB4_VECTORS_DIR=\"${CMAKE_CURRENT_SOURCE_DIR}/tests/vectors\"
    )
    lab4_set_warnings(lab4_tests)
    add_test(NAME lab4_unit_tests COMMAND lab4_tests)
    add_test(NAME lab4_nist_kat
        COMMAND $<TARGET_FILE:hashtool> --kat
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/vectors/nist_hash_vectors.json"
    )
endif()