@echo off
setlocal
rem Build and test Lab 3 with the active x64 Visual Studio toolchain.
cd /d "%~dp0.."
where cmake >nul 2>nul || (echo ERROR: cmake not found in PATH & exit /b 1)
where cl >nul 2>nul || (echo ERROR: run from an x64 Visual Studio Developer Command Prompt & exit /b 1)
cmake -S . -B build_windows_msvc -A x64 -DCMAKE_BUILD_TYPE=Release || exit /b 1
cmake --build build_windows_msvc --config Release || exit /b 1
ctest --test-dir build_windows_msvc -C Release --output-on-failure
if errorlevel 1 exit /b 1
exit /b 0
