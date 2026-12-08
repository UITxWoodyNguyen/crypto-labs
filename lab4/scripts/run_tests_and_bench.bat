@echo off
rem Lab 4 - automated tests, negative tests, attacks and benchmark (Windows).
rem Run from the lab4\ directory after building (MSVC: build_windows_msvc\Release).
rem Optional environment variables:
rem   RUNS=30  WARMUP=2  DATA_SEED=0x9e3779b97f4a7c15  OPS_PER_BLOCK=(adaptive)
rem   QUICK=1 (skip 1 GiB)  MD5_FASTCOLL=C:\path\md5_fastcoll.exe
rem   BIN_DIR=build_windows_msvc\Release   OS_DIR=Output\windows
setlocal enabledelayedexpansion
cd /d "%~dp0\.."

if not defined OS_DIR set "OS_DIR=Output\windows"
if not defined BIN_DIR set "BIN_DIR=build_windows_msvc\Release"
if not defined RUNS set "RUNS=30"
if not defined WARMUP set "WARMUP=2"
if not defined DATA_SEED set "DATA_SEED=0x9e3779b97f4a7c15"
set "OPS_ARG="
if defined OPS_PER_BLOCK set "OPS_ARG=--ops-per-block %OPS_PER_BLOCK%"
set "BIN=%BIN_DIR%\hashtool.exe"
for %%I in ("%BIN%") do set "BIN=%%~fI"
set "TEST_BIN=%BIN_DIR%\lab4_tests.exe"
set "LE_BIN=%BIN_DIR%\length_extension_demo.exe"
set /a FAILS=0

if not exist "%BIN%" (echo ERROR: %BIN% not found - build first, see README & exit /b 2)
if not exist "%TEST_BIN%" (echo ERROR: %TEST_BIN% not found - build with BUILD_TESTS=ON first & exit /b 2)

echo Using hashtool: %BIN%

echo === [1/6] Khoi tao cau truc thu muc %OS_DIR% ===
for %%D in (test_results benchmarks logs attacks\md5_collision attacks\length_extension) do (
  if not exist "%OS_DIR%\%%D" mkdir "%OS_DIR%\%%D"
)

echo === [2/6] Thong tin phan cung/OS ===
powershell -NoProfile -Command ^
  "$c=Get-CimInstance Win32_Processor; $o=Get-CimInstance Win32_OperatingSystem;" ^
  "'date_utc: ' + (Get-Date).ToUniversalTime().ToString('o');" ^
  "'os: ' + $o.Caption + ' ' + $o.Version;" ^
  "'cpu: ' + $c.Name + ' | cores=' + $c.NumberOfCores + ' threads=' + $c.NumberOfLogicalProcessors;" ^
  "'ram_GB: ' + [math]::Round($o.TotalVisibleMemorySize/1MB,1);" ^
  "'power plan: ' + (powercfg /getactivescheme);" ^
  "'(set power plan to High performance for the report)'" > "%OS_DIR%\logs\hardware.txt"
type "%OS_DIR%\logs\hardware.txt"

echo === [3/6] Unit tests ^& NIST KATs ===
"%TEST_BIN%" > "%OS_DIR%\logs\unit_tests.log" 2>&1
if errorlevel 1 (echo UNIT TESTS FAILED & set /a FAILS+=1) else echo unit tests PASS
"%BIN%" --kat tests\vectors\nist_hash_vectors.json > "%OS_DIR%\test_results\kat_results.txt" 2>&1
if errorlevel 1 (echo KAT FAILED & set /a FAILS+=1) else (echo KAT PASS & findstr /C:"KAT summary" "%OS_DIR%\test_results\kat_results.txt")

echo === [4/6] Negative tests (fail-closed: every case MUST exit non-zero) ===
set "NEG=%OS_DIR%\test_results\negative_tests.log"
type nul > "%NEG%"
>>"%NEG%" echo hashtool: %BIN%
>>"%NEG%" echo started: %DATE% %TIME%
set "V=tests\vectors\nist_hash_vectors.json"
call :neg "unsupported algorithm md4"          hash --algo md4 --in %V%
call :neg "legacy md5 without --allow-legacy"  hash --algo md5 --in %V%
call :neg "SHAKE without --outlen"             hash --algo shake256 --in %V%
call :neg "fixed-size hash with --outlen"      hash --algo sha256 --in %V% --outlen 8
call :neg "SHAKE outlen above cap"             hash --algo shake128 --in %V% --outlen 99999999
call :neg "missing input file"                 hash --algo sha256 --in non_existent_file.bin
call :neg "directory as input"                 hash --algo sha256 --in tests
call :neg "no input given"                     hash --algo sha256
call :neg "unknown option"                     hash --algo sha256 --in %V% --turbo
call :neg "bad --encode"                       hash --algo sha256 --in %V% --encode rot13
call :neg "unknown command"                    frobnicate
call :neg "KAT file missing"                   --kat no_such_vectors.json
call :neg "gen-data zero seed rejected"        gen-data --size 1024 --seed 0 --out "%TEMP%\lab4_zero_seed.bin"
call :neg "gen-data zero size rejected"        gen-data --size 0 --out "%TEMP%\lab4_zero_size.bin"
del "%TEMP%\lab4_zero_seed.bin" "%TEMP%\lab4_zero_size.bin" 2>nul

echo --- X.509 evidence + tampering (needs openssl.exe in PATH) ---
rem Apache Lounge ships openssl.exe; use it when none is in PATH
where openssl >nul 2>&1
if errorlevel 1 if exist "C:\Apache24\bin\openssl.exe" set "PATH=%PATH%;C:\Apache24\bin"
if exist "C:\Apache24\conf\openssl.cnf" if not defined OPENSSL_CONF set "OPENSSL_CONF=C:\Apache24\conf\openssl.cnf"
where openssl >nul 2>&1
if errorlevel 1 (
  echo openssl.exe not found - X.509 scenarios skipped
) else (
  set "P=pki_tls\out"
  if not exist "!P!\server.crt" (
    mkdir "!P!" 2>nul
    openssl ecparam -name prime256v1 -genkey -noout -out "!P!\ca.key"
    openssl req -x509 -new -key "!P!\ca.key" -sha256 -days 825 -out "!P!\ca.crt" -subj "/C=VN/O=Lab4/CN=Lab4 Test Root CA" -addext "basicConstraints=critical,CA:TRUE,pathlen:0" -addext "keyUsage=critical,keyCertSign,cRLSign" -addext "subjectKeyIdentifier=hash"
    openssl ecparam -name prime256v1 -genkey -noout -out "!P!\server.key"
    openssl req -new -key "!P!\server.key" -out "!P!\server.csr" -subj "/C=VN/O=Lab4/CN=localhost"
    > "!P!\server.ext" (echo basicConstraints=critical,CA:FALSE& echo keyUsage=critical,digitalSignature& echo extendedKeyUsage=serverAuth& echo subjectAltName=DNS:localhost,IP:127.0.0.1& echo subjectKeyIdentifier=hash& echo authorityKeyIdentifier=keyid:always)
    openssl x509 -req -in "!P!\server.csr" -CA "!P!\ca.crt" -CAkey "!P!\ca.key" -CAcreateserial -out "!P!\server.crt" -days 90 -sha256 -extfile "!P!\server.ext"
  )
  "%BIN%" cert-verify --cert "!P!\server.crt" --issuer "!P!\ca.crt" --out "%OS_DIR%\test_results\cert_info.json" > nul 2>&1
  if errorlevel 1 (echo FAIL leaf+issuer should verify & set /a FAILS+=1) else echo PASS cert verified with issuer
  call :neg "leaf without issuer key - not trusted" cert-verify --cert "!P!\server.crt"
  call :neg "leaf as its own issuer"                cert-verify --cert "!P!\server.crt" --issuer "!P!\server.crt"
  rem tamper: flip one char of the Subject CN in a DER copy, and the last signature byte
  openssl x509 -in "!P!\server.crt" -outform DER -out "%TEMP%\lab4_s.der"
  powershell -NoProfile -Command "$b=[IO.File]::ReadAllBytes('%TEMP%\lab4_s.der'); $t=[Text.Encoding]::ASCII.GetBytes('localhost'); $offset=-1; for($i=0;$i -le $b.Length-$t.Length;$i++){ $m=$true; for($j=0;$j -lt $t.Length;$j++){ if($b[$i+$j] -ne $t[$j]){$m=$false;break} }; if($m){ $offset=$i;break } }; if($offset -lt 0){ exit 1 }; $b[$offset]=[byte][char]'m'; [IO.File]::WriteAllBytes('%TEMP%\lab4_t.der',$b); $b=[IO.File]::ReadAllBytes('%TEMP%\lab4_s.der'); $b[$b.Length-1]=0; [IO.File]::WriteAllBytes('%TEMP%\lab4_u.der',$b)"
  if errorlevel 1 (
    echo FAIL could not create tampered certificate>> "%NEG%"
    echo FAIL could not create tampered certificate
    set /a FAILS+=1
  ) else (
  call :neg "tampered TBS subject CN"    cert-verify --cert "%TEMP%\lab4_t.der" --issuer "!P!\ca.crt"
  call :neg "tampered signature value"    cert-verify --cert "%TEMP%\lab4_u.der" --issuer "!P!\ca.crt"
  )
  del "%TEMP%\lab4_s.der" "%TEMP%\lab4_t.der" "%TEMP%\lab4_u.der" 2>nul
  rem TLS evidence: only if Apache installed by pki_tls\install_apache_tls.bat is listening on 443
  powershell -NoProfile -Command "if ((Test-NetConnection 127.0.0.1 -Port 443 -WarningAction SilentlyContinue).TcpTestSucceeded) { exit 0 } else { exit 1 }" >nul 2>&1
  if errorlevel 1 (
    echo ^(no HTTPS server on :443 - run pki_tls\install_apache_tls.bat, start Apache, then pki_tls\tls_check.bat^)
  ) else (
    call "%~dp0..\pki_tls\tls_check.bat" C:\Apache24 localhost 443 >nul
    echo TLS evidence saved to %OS_DIR%\test_results\tls_verification.log
  )
)

echo === [5/6] Practical attacks (offline sandbox, test keys only) ===
if exist "%LE_BIN%" (
  "%LE_BIN%" selftest --out-dir "%OS_DIR%\attacks\length_extension" > "%OS_DIR%\attacks\length_extension\run.log" 2>&1
  if errorlevel 1 (echo length-extension selftest FAILED & set /a FAILS+=1) else echo length-extension selftest PASS
)
if defined MD5_FASTCOLL (
  python attacks\md5_collision\make_md5_collision_demo.py --fastcoll "%MD5_FASTCOLL%" --out-dir "%OS_DIR%\attacks\md5_collision" --hashtool "%BIN%"
  if errorlevel 1 set /a FAILS+=1
) else echo (MD5_FASTCOLL not set - skipping collision demo)

echo === [6/6] Benchmark (N=%RUNS%, warm-up %WARMUP%s, seed=%DATA_SEED%, adaptive ops/block) ===
set "DATA=%TEMP%\lab4_bench_data"
if not exist "%DATA%" mkdir "%DATA%"
rem Deterministic fixed-seed synthetic *data* (identical across Windows & Linux; never used as keys).
"%BIN%" gen-data --size 1048576 --seed %DATA_SEED% --out "%DATA%\1MB.bin" || set /a FAILS+=1
"%BIN%" gen-data --size 104857600 --seed %DATA_SEED% --out "%DATA%\100MB.bin" || set /a FAILS+=1
set "LABELS=1MB 100MB"
if not "%QUICK%"=="1" ("%BIN%" gen-data --size 1073741824 --seed %DATA_SEED% --out "%DATA%\1GB.bin" || set /a FAILS+=1) & set "LABELS=1MB 100MB 1GB"
"%BIN%" hash --algo sha256 --in "%DATA%\1MB.bin" > "%TEMP%\lab4_1mb_sha256.txt"
set "DATA_1MB_SHA256="
for /f "usebackq tokens=1" %%H in ("%TEMP%\lab4_1mb_sha256.txt") do if not defined DATA_1MB_SHA256 set "DATA_1MB_SHA256=%%H"
del "%TEMP%\lab4_1mb_sha256.txt" 2>nul
>>"%OS_DIR%\logs\hardware.txt" echo bench_data_seed: %DATA_SEED%
>>"%OS_DIR%\logs\hardware.txt" echo bench_1MB_sha256: !DATA_1MB_SHA256!
if defined OPS_PER_BLOCK (
  >>"%OS_DIR%\logs\hardware.txt" echo bench_ops_per_block: %OPS_PER_BLOCK%
) else (
  >>"%OS_DIR%\logs\hardware.txt" echo bench_ops_per_block: adaptive^(~128MiB/block^)
)
echo bench_data_seed=%DATA_SEED%  bench_1MB_sha256=!DATA_1MB_SHA256!
set "CSV=%OS_DIR%\benchmarks\benchmark_results.csv"
if exist "%CSV%" del "%CSV%"
for %%A in (sha256 sha512 sha3-256 sha3-512) do (
  for %%L in (%LABELS%) do (
    for %%M in (stream mmap) do (
      echo   %%A ^| %%L ^| %%M
      "%BIN%" bench --algo %%A --in "%DATA%\%%L.bin" --io %%M --runs %RUNS% --warmup-sec %WARMUP% --data-seed %DATA_SEED% %OPS_ARG% --size-label %%L --os-label windows --csv "%CSV%"
      if errorlevel 1 set /a FAILS+=1
    )
  )
)
rmdir /s /q "%DATA%"

echo.
if %FAILS%==0 (echo === ALL CHECKS PASSED. Results in %OS_DIR% ===) else (echo === %FAILS% CHECK^(S^) FAILED - see logs in %OS_DIR% === & exit /b 1)
endlocal
exit /b 0

:neg
rem usage: call :neg "description" args...
set "DESC=%~1"
shift
"%BIN%" %1 %2 %3 %4 %5 %6 %7 %8 %9 > nul 2> "%TEMP%\lab4_neg_err.txt"
set "RC=%ERRORLEVEL%"
if not "%RC%"=="0" (
  echo PASS [exit=%RC%] [rejected] %DESC%>> "%NEG%"
  echo PASS [exit=%RC%] [rejected] %DESC%
) else (
  echo FAIL [exit=0] [ACCEPTED] %DESC%>> "%NEG%"
  echo FAIL [exit=0] [ACCEPTED] %DESC%
  set /a FAILS+=1
)
goto :eof
