@echo off
REM Benchmark theo protocol dong bo N=100 cua Lab 3. Ket qua -> Output\windows\{csv,logs}
REM Dung: scripts\bench.bat [build_windows_msvc]
REM Bien moi truong tuy chon: RUNS=100 KEYGEN_RUNS=100 RSA_BLOCK=100 HYBRID_BLOCK=0 WARMUP=1.0 KEYGEN_WARMUP=1.0
setlocal EnableDelayedExpansion
cd /d "%~dp0.."
set "DIR=%~1"
if "%DIR%"=="" set "DIR=build_windows_msvc"
set "BIN=%DIR%\rsatool.exe"
if not exist "%BIN%" set "BIN=%DIR%\Release\rsatool.exe"
if not exist "%BIN%" ( echo Khong thay rsatool.exe trong %DIR% & exit /b 1 )
for %%A in ("%DIR%") do set "NAME=%%~nxA"
for /f "tokens=3 delims=_" %%C in ("%NAME%") do set "COMPILER=%%C"

if not defined RUNS set "RUNS=100"
if not defined KEYGEN_RUNS set "KEYGEN_RUNS=100"
if not defined RSA_BLOCK set "RSA_BLOCK=100"
if not defined HYBRID_BLOCK set "HYBRID_BLOCK=0"
if not defined WARMUP set "WARMUP=1.0"
if not defined KEYGEN_WARMUP set "KEYGEN_WARMUP=1.0"

set "STORAGE_INFO=unknown"
for /f "usebackq delims=" %%S in (`powershell -NoProfile -Command "$d=Get-PhysicalDisk | ForEach-Object { $_.FriendlyName + ' (' + $_.MediaType + '/' + $_.BusType + ')' }; if($d){ $d -join '; ' } else { 'unknown' }" 2^>nul`) do set "STORAGE_INFO=%%S"

set "POWER_INFO=unknown"
for /f "usebackq delims=" %%P in (`powershell -NoProfile -Command "(powercfg /getactivescheme) -replace '^Power Scheme GUID:\s*',''" 2^>nul`) do set "POWER_INFO=%%P"

if not exist Output\windows\csv mkdir Output\windows\csv
if not exist Output\windows\logs mkdir Output\windows\logs
"%BIN%" bench --what all --bits both ^
  --runs %RUNS% --keygen-runs %KEYGEN_RUNS% --rsa-block %RSA_BLOCK% --hybrid-block %HYBRID_BLOCK% ^
  --warmup %WARMUP% --keygen-warmup %KEYGEN_WARMUP% ^
  --storage "%STORAGE_INFO%" --power-plan "%POWER_INFO%" ^
  --hw-json "Output\windows\csv\hardware.json" ^
  --csv "Output\windows\csv\bench_windows_%COMPILER%.csv" > Output\windows\logs\bench.log
if errorlevel 1 (type Output\windows\logs\bench.log & exit /b 1)
type Output\windows\logs\bench.log
