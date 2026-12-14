@echo off
setlocal EnableExtensions EnableDelayedExpansion

REM ===========================================================================
REM bench.bat - Run standardized Lab 6 benchmark suite on Windows
REM Usage (from lab6\):
REM     scripts\bench.bat [msvc^|gcc^|clang]
REM Env overrides:
REM     RUNS=30 (30..100)  KEYGEN_RUNS=30  WARMUP=1.5  BLOCK_OPS=1000
REM     MAX_BLOCK_BYTES=67108864  SEED=0x9e3779b97f4a7c15  TIMING_ITERS=2000
REM ===========================================================================

cd /d "%~dp0\.."

set "COMPILER=%~1"
if "%COMPILER%"=="" set "COMPILER=msvc"
if /I "%COMPILER%"=="mingw" set "COMPILER=gcc"

if /I "%COMPILER%"=="msvc" (
    set "BIN_DIR=build_windows_msvc\Release"
) else if /I "%COMPILER%"=="gcc" (
    set "BIN_DIR=build_windows_gcc"
) else if /I "%COMPILER%"=="clang" (
    set "BIN_DIR=build_windows_clang"
) else (
    echo [ERROR] Unknown compiler: %COMPILER% ^(expected msvc, gcc, or clang^)
    exit /b 1
)

set "PQTOOL=%BIN_DIR%\pqtool.exe"
set "PQBENCH=%BIN_DIR%\pqbench.exe"
if not exist "%PQBENCH%" (
    echo [ERROR] %PQBENCH% not found. Build first: scripts\build_windows.bat %COMPILER%
    exit /b 1
)

if not defined RUNS set "RUNS=30"
if not defined KEYGEN_RUNS set "KEYGEN_RUNS=30"
if not defined WARMUP set "WARMUP=1.5"
if not defined BLOCK_OPS set "BLOCK_OPS=1000"
if not defined MAX_BLOCK_BYTES set "MAX_BLOCK_BYTES=67108864"
if not defined SEED set "SEED=0x9e3779b97f4a7c15"
if not defined TIMING_ITERS set "TIMING_ITERS=2000"

set "OS_DIR=Output\windows"
for %%D in (benchmarks logs tables plots kat) do (
    if not exist "%OS_DIR%\%%D" mkdir "%OS_DIR%\%%D"
)

echo === [1/5] Recording hardware/OS/compiler metadata ===
"%PQBENCH%" info > "%OS_DIR%\logs\hardware.json"
if errorlevel 1 exit /b 1
type "%OS_DIR%\logs\hardware.json"

echo.
echo === [2/5] Running KAT verification ===
if exist "%PQTOOL%" (
    "%PQTOOL%" --kat kat\vectors.json > "%OS_DIR%\kat\kat_results.txt"
    if errorlevel 1 (echo [ERROR] KAT failed & exit /b 1)
    findstr /C:"KAT summary" "%OS_DIR%\kat\kat_results.txt"
)

echo.
echo === [3/5] Running pqbench core suite ^(N=%RUNS%, warmup=%WARMUP%s, block_ops=%BLOCK_OPS%, seed=%SEED%^) ===
for %%A in (mldsa-44 mldsa-65 mldsa-87 mlkem-512 mlkem-768 mlkem-1024) do (
    echo --- Benchmarking %%A ---
    "%PQBENCH%" run --algos %%A ^
        --sizes 1024,16384,1048576,8388608 ^
        --runs %RUNS% --keygen-runs %KEYGEN_RUNS% ^
        --warmup-sec %WARMUP% --block-ops %BLOCK_OPS% ^
        --max-block-bytes %MAX_BLOCK_BYTES% --seed %SEED% ^
        --out "%OS_DIR%\benchmarks\windows_%%A.json"
    if errorlevel 1 (echo [ERROR] pqbench run failed for %%A & exit /b 1)
)

echo.
echo === [4/5] Running Bonus B timing-variance benchmarks ^(iters=%TIMING_ITERS%^) ===
"%PQBENCH%" timing --algo mldsa-44 --iters %TIMING_ITERS% --warmup-sec 1.0 --seed %SEED% --out "%OS_DIR%\benchmarks\windows_timing_mldsa-44.json"
if errorlevel 1 exit /b 1
"%PQBENCH%" timing --algo mlkem-512 --iters %TIMING_ITERS% --warmup-sec 1.0 --seed %SEED% --out "%OS_DIR%\benchmarks\windows_timing_mlkem-512.json"
if errorlevel 1 exit /b 1

echo.
echo === [5/5] Running ML-DSA rejection-sampling distribution study ^(iters=%TIMING_ITERS%^) ===
"%PQBENCH%" signdist --algo mldsa-44 --iters %TIMING_ITERS% --warmup-sec 1.0 --seed %SEED% --out "%OS_DIR%\benchmarks\windows_signdist_mldsa-44.json"
if errorlevel 1 exit /b 1

echo.
echo SUCCESS^! Raw Windows benchmark JSONs saved under %OS_DIR%\benchmarks\
echo Next step: python scripts\plot_bench.py
exit /b 0
