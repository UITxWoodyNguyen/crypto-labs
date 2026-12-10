@echo off
setlocal EnableExtensions EnableDelayedExpansion

REM ===========================================================================
REM build_windows.bat - Build & test Lab 5 (sigtool, sigbench) on Windows
REM Usage (from lab5 folder):
REM     scripts\build_windows.bat [msvc^|gcc^|mingw^|clang] [clean]
REM Env vars (optional):
REM     CRYPTOPP_ROOT_DIR  Crypto++ root (default: D:/UIT/NT219/libs/cryptopp)
REM     OPENSSL_ROOT_DIR   OpenSSL root (default: D:/UIT/NT219/libs/openssl/{msvc,gcc,clang})
REM     USE_VCPKG=1        Use VCPKG_ROOT toolchain instead of local NT219 libs
REM ===========================================================================

cd /d "%~dp0\.."

set "COMPILER="
set "ACTION="

:PARSE_ARGS
if "%~1"=="" goto :DONE_PARSE
if /I "%~1"=="msvc"  set "COMPILER=msvc"  & shift & goto :PARSE_ARGS
if /I "%~1"=="gcc"   set "COMPILER=gcc"   & shift & goto :PARSE_ARGS
if /I "%~1"=="mingw" set "COMPILER=gcc"   & shift & goto :PARSE_ARGS
if /I "%~1"=="clang" set "COMPILER=clang" & shift & goto :PARSE_ARGS
if /I "%~1"=="clean" set "ACTION=clean"   & shift & goto :PARSE_ARGS
echo [WARN] Unknown argument: %~1
shift
goto :PARSE_ARGS

:DONE_PARSE
if "%COMPILER%"=="" set "COMPILER=msvc"

if /I "%ACTION%"=="clean" (
    echo Cleaning Lab 5 Windows build directories...
    for /d %%D in (build_windows_*) do (
        echo Removing %%D
        rmdir /s /q "%%D" 2>nul
    )
    exit /b 0
)

set "VALID_COMPILER=0"
if /I "%COMPILER%"=="msvc"  set "VALID_COMPILER=1"
if /I "%COMPILER%"=="gcc"   set "VALID_COMPILER=1"
if /I "%COMPILER%"=="clang" set "VALID_COMPILER=1"
if "%VALID_COMPILER%"=="0" (
    echo [ERROR] Invalid compiler: %COMPILER%
    echo Usage: scripts\build_windows.bat ^<msvc^|gcc^|mingw^|clang^> [clean]
    exit /b 1
)

where cmake >nul 2>nul
if errorlevel 1 (
    echo [ERROR] cmake not found in PATH.
    exit /b 1
)

set "TOOLCHAIN_OPT="
if "%USE_VCPKG%"=="1" if defined VCPKG_ROOT (
    if exist "%VCPKG_ROOT%\scripts\buildsystems\vcpkg.cmake" (
        set "TOOLCHAIN_OPT="-DCMAKE_TOOLCHAIN_FILE=%VCPKG_ROOT%\scripts\buildsystems\vcpkg.cmake" -DVCPKG_TARGET_TRIPLET=x64-windows"
    )
)

if /I "%COMPILER%"=="msvc" (
    set "BUILD_DIR=build_windows_msvc"
    set "CMAKE_CXX_COMPILER="
    if not defined OPENSSL_ROOT_DIR set "OPENSSL_ROOT_DIR=D:/UIT/NT219/libs/openssl/msvc"
    where cl >nul 2>nul
    if errorlevel 1 (
        echo [ERROR] MSVC compiler ^(cl.exe^) not found.
        echo Run from an x64 Visual Studio Developer Command Prompt.
        exit /b 1
    )
)

if /I "%COMPILER%"=="gcc" (
    set "BUILD_DIR=build_windows_gcc"
    set "CMAKE_CXX_COMPILER=-DCMAKE_CXX_COMPILER=g++.exe"
    if not defined OPENSSL_ROOT_DIR set "OPENSSL_ROOT_DIR=D:/UIT/NT219/libs/openssl/gcc"
    where g++.exe >nul 2>nul
    if errorlevel 1 (
        echo [ERROR] g++.exe not found in PATH. Use C:\msys64\mingw64\bin\g++.exe
        exit /b 1
    )
)

if /I "%COMPILER%"=="clang" (
    set "BUILD_DIR=build_windows_clang"
    set "CMAKE_CXX_COMPILER=-DCMAKE_CXX_COMPILER=clang++.exe"
    if not defined OPENSSL_ROOT_DIR set "OPENSSL_ROOT_DIR=D:/UIT/NT219/libs/openssl/clang"
    where clang++.exe >nul 2>nul
    if errorlevel 1 (
        echo [ERROR] clang++.exe not found in PATH. Use C:\msys64\mingw64\bin\clang++.exe
        exit /b 1
    )
)

if not defined CRYPTOPP_ROOT_DIR set "CRYPTOPP_ROOT_DIR=D:/UIT/NT219/libs/cryptopp"

echo.
echo ================================================================================
echo Building Lab 5 - Classical Digital Signatures ^(sigtool, sigbench^)
echo Compiler:      %COMPILER%
echo Build dir:     %BUILD_DIR%
echo Crypto++ root: %CRYPTOPP_ROOT_DIR%
echo OpenSSL root:  %OPENSSL_ROOT_DIR%
echo ================================================================================
echo.

echo == 1/3 Configure ==
if /I "%COMPILER%"=="msvc" (
    cmake -S . -B "%BUILD_DIR%" -A x64 %TOOLCHAIN_OPT% ^
        -DCMAKE_BUILD_TYPE=Release ^
        -DCRYPTOPP_ROOT_DIR="%CRYPTOPP_ROOT_DIR%" ^
        -DOPENSSL_ROOT_DIR="%OPENSSL_ROOT_DIR%"
) else (
    cmake -S . -B "%BUILD_DIR%" -G "MinGW Makefiles" %CMAKE_CXX_COMPILER% ^
        -DCMAKE_BUILD_TYPE=Release ^
        -DCRYPTOPP_ROOT_DIR="%CRYPTOPP_ROOT_DIR%" ^
        -DOPENSSL_ROOT_DIR="%OPENSSL_ROOT_DIR%"
)
if errorlevel 1 (
    echo [ERROR] Configure failed.
    exit /b 1
)

echo == 2/3 Build ==
cmake --build "%BUILD_DIR%" --config Release --parallel
if errorlevel 1 (
    echo [ERROR] Build failed.
    exit /b 1
)

echo == 3/3 Test ==
if /I "%COMPILER%"=="clang" (
    echo Windows Clang: build/link verified ^(runtime CTest/KAT skipped due to prebuilt Crypto++ ABI mismatch; use msvc or gcc to run tests^).
) else (
    pushd "%BUILD_DIR%"
    ctest -C Release --output-on-failure
    set "CTEST_RC=!ERRORLEVEL!"
    popd
    if not "!CTEST_RC!"=="0" (
        echo [ERROR] CTest failed.
        exit /b 1
    )
)

echo.
echo ================================================================================
echo SUCCESS! Binary directory: %CD%\%BUILD_DIR%
echo ================================================================================
exit /b 0
