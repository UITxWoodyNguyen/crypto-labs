@echo off
REM Windows 10/11, Visual Studio 2022 (MSVC) + vcpkg (manifest mode installs the dependencies for you).
REM   1) git clone https://github.com/microsoft/vcpkg && vcpkg\bootstrap-vcpkg.bat
REM   2) set VCPKG_ROOT=C:\path\to\vcpkg
REM   3) run this script from a "x64 Native Tools Command Prompt for VS 2022"
setlocal
cd /d "%~dp0\.."
if "%VCPKG_ROOT%"=="" ( echo Please set VCPKG_ROOT & exit /b 1 )
if not exist build mkdir build
cd build
cmake .. -DCMAKE_TOOLCHAIN_FILE="%VCPKG_ROOT%\scripts\buildsystems\vcpkg.cmake" -DVCPKG_TARGET_TRIPLET=x64-windows
if errorlevel 1 exit /b 1
cmake --build . --config Release --parallel
if errorlevel 1 exit /b 1
ctest -C Release --output-on-failure
if errorlevel 1 exit /b 1
echo OK -^> %cd%\Release\pqtool.exe  and  pqbench.exe
