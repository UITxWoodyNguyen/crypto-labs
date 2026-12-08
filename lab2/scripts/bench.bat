@echo off
setlocal EnableExtensions

cd /d "%~dp0\.."
if not defined OUT_DIR set "OUT_DIR=%CD%\Output\windows\bench_v2"
if not exist "%OUT_DIR%" mkdir "%OUT_DIR%"

if defined AESTOOL (
    set "TOOL=%AESTOOL%"
) else if exist "build_windows_msvc\Release\aestool.exe" (
    set "TOOL=build_windows_msvc\Release\aestool.exe"
) else if exist "build_windows_gcc\aestool.exe" (
    set "TOOL=build_windows_gcc\aestool.exe"
) else if exist "build_windows_clang\aestool.exe" (
    set "TOOL=build_windows_clang\aestool.exe"
) else (
    echo [ERROR] aestool executable not found.
    echo         Set AESTOOL or build with scripts\build_windows.bat first.
    exit /b 1
)

rem Unified protocol (v2): runs in [30, 100], backend-independent fixed ops/run (~16 MiB/run capped [1, 1000]).
rem Baseline v1 CSVs remain preserved in Output\windows\bench\.
call :run_bench 1MiB 30 1000
if errorlevel 1 exit /b 1
call :run_bench 100MiB 30 1000
if errorlevel 1 exit /b 1
call :run_bench 1GiB 30 1000
if errorlevel 1 exit /b 1
exit /b 0

:run_bench
echo [INFO] %~1: %~2 runs, %~3 ops/run, warmup 1.5s ^> %OUT_DIR%\bench_windows_%~1.csv
"%TOOL%" bench --sizes %~1 --runs %~2 --ops %~3 --warmup 1.5 --csv "%OUT_DIR%\bench_windows_%~1.csv"
exit /b %errorlevel%
