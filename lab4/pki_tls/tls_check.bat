@echo off
rem Collects the TLS evidence for Lab 4 (Apache Lounge). Needs the server running.
rem usage: pki_tls\tls_check.bat [C:\Apache24] [host] [port]
setlocal EnableExtensions
set "AP=%~1"
if "%AP%"=="" set "AP=C:\Apache24"
set "HOST=%~2"
if "%HOST%"=="" set "HOST=localhost"
set "PORT=%~3"
if "%PORT%"=="" set "PORT=443"
set "CA=%~dp0out\ca.crt"
set "OUTF=%~dp0..\Output\windows\test_results\tls_verification.log"
set "OSSL=openssl"
if exist "%AP%\bin\openssl.exe" set "OSSL=%AP%\bin\openssl.exe"
if exist "%AP%\conf\openssl.cnf" set "OPENSSL_CONF=%AP%\conf\openssl.cnf"
if not exist "%~dp0..\Output\windows\test_results" mkdir "%~dp0..\Output\windows\test_results"
set "SC="%OSSL%" s_client -connect %HOST%:%PORT% -servername %HOST%"
set "TMPF=%TEMP%\lab4_sc.txt"

> "%OUTF%" echo === %DATE% %TIME%  target %HOST%:%PORT% ===
>>"%OUTF%" "%OSSL%" version

>>"%OUTF%" echo.
>>"%OUTF%" echo --- [1] TLS 1.3: chain + hostname verification ---
%SC% -CAfile "%CA%" -tls1_3 -verify_hostname %HOST% -verify_return_error -showcerts < nul > "%TMPF%" 2>&1
findstr /C:" s:" /C:" i:" /C:"a:PKEY" /C:"Protocol" /C:"Cipher is" /C:"Peer sig" /C:"Server Temp" /C:"Verification" /C:"Verified peername" /C:"Verify return" "%TMPF%" >> "%OUTF%"

>>"%OUTF%" echo.
>>"%OUTF%" echo --- [2] TLS 1.2 ---
%SC% -CAfile "%CA%" -tls1_2 -verify_return_error < nul > "%TMPF%" 2>&1
findstr /C:"Protocol" /C:"Cipher is" /C:"Peer sig" /C:"Server Temp" /C:"Verification" /C:"Verify return" "%TMPF%" >> "%OUTF%"

>>"%OUTF%" echo.
>>"%OUTF%" echo --- [3] NEGATIVE: TLS 1.1 must be refused ---
%SC% -tls1_1 -cipher "ALL:@SECLEVEL=0" < nul > "%TMPF%" 2>&1
findstr /I /C:"alert" /C:"error" /C:"no protocols" /C:"wrong version" /C:"unsupported" "%TMPF%" >> "%OUTF%"

>>"%OUTF%" echo.
>>"%OUTF%" echo --- [4] NEGATIVE: TLS 1.0 must be refused ---
%SC% -tls1 -cipher "ALL:@SECLEVEL=0" < nul > "%TMPF%" 2>&1
findstr /I /C:"alert" /C:"error" /C:"no protocols" /C:"wrong version" /C:"unsupported" "%TMPF%" >> "%OUTF%"

>>"%OUTF%" echo.
>>"%OUTF%" echo --- [5] NEGATIVE: RSA key exchange / CBC suite must be refused ---
%SC% -tls1_2 -cipher "AES128-SHA:@SECLEVEL=0" < nul > "%TMPF%" 2>&1
findstr /I /C:"alert" /C:"handshake failure" /C:"no cipher" "%TMPF%" >> "%OUTF%"

>>"%OUTF%" echo.
>>"%OUTF%" echo --- [6] NEGATIVE: untrusted CA must fail verification ---
%SC% -verify_return_error -no-CAfile -no-CApath < nul > "%TMPF%" 2>&1
findstr /I /C:"verify error" /C:"Verification error" "%TMPF%" >> "%OUTF%"

rem ---- [7] parse the SERVED leaf certificate with our own tool ----
set "HT=%~dp0..\build\Release\hashtool.exe"
if not exist "%HT%" set "HT=%~dp0..\build\hashtool.exe"
if exist "%HT%" (
  >>"%OUTF%" echo.
  >>"%OUTF%" echo --- [7] Served certificate analysed by hashtool ---
  %SC% -showcerts < nul > "%TMPF%" 2>&1
  powershell -NoProfile -Command "$t=Get-Content -Raw '%TMPF%'; if($t -match '(?s)(-----BEGIN CERTIFICATE-----.*?-----END CERTIFICATE-----)'){ Set-Content -Encoding ascii '%TEMP%\lab4_leaf.pem' $matches[1] }"
  "%HT%" cert-verify --cert "%TEMP%\lab4_leaf.pem" --issuer "%CA%" 2>&1 | findstr /C:"subject" /C:"issuer" /C:"status" /C:"RESULT" >> "%OUTF%"
)
del "%TMPF%" 2>nul
type "%OUTF%"
echo.
echo Saved to %OUTF%
endlocal
