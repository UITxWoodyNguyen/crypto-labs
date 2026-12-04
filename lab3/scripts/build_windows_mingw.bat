@echo off
setlocal
rem Build and test Lab 3 with MinGW-w64 GCC.
cd /d "%~dp0.."
where cmake >nul 2>nul || (echo ERROR: cmake not found in PATH & exit /b 1)
where g++.exe >nul 2>nul || (echo ERROR: g++.exe not found in PATH & exit /b 1)
cmake -S . -B build_windows_gcc -G "MinGW Makefiles" -DCMAKE_CXX_COMPILER=g++.exe -DCMAKE_BUILD_TYPE=Release || exit /b 1
cmake --build build_windows_gcc --config Release || exit /b 1
ctest --test-dir build_windows_gcc -C Release --output-on-failure
if errorlevel 1 exit /b 1
exit /b 0
