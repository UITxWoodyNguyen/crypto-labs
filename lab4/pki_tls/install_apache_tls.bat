@echo off
rem ===========================================================================
rem Lab 4 - install ECDSA TLS into Apache Lounge 2.4.x   (default ServerRoot C:\Apache24)
rem usage (open cmd AS ADMINISTRATOR):   pki_tls\install_apache_tls.bat [C:\Apache24]
rem What it does (idempotent):
rem   1. creates an offline lab PKI (ECDSA P-256 root CA + server cert, SAN localhost) with the
rem      openssl.exe that ships inside Apache Lounge  -> pki_tls\out\   (TEST KEYS ONLY)
rem   2. copies fullchain.pem / server.key / ca.crt to  %AP%\conf\tls\
rem   3. installs apache_lab4_ssl.conf as %AP%\conf\extra\lab4-ssl.conf
rem   4. appends ONE "Include" line to httpd.conf (backup: httpd.conf.lab4.bak) and runs httpd -t
rem Prerequisite: Visual C++ Redistributable 2017-2026 x64 (needed by Apache Lounge itself).
rem ===========================================================================
setlocal EnableExtensions
set "AP=%~1"
if "%AP%"=="" set "AP=C:\Apache24"
set "HERE=%~dp0"
set "OUT=%HERE%out"

if not exist "%AP%\bin\httpd.exe" echo [ERROR] %AP%\bin\httpd.exe not found. Unzip Apache24 to C:\Apache24 or pass the folder as argument.& exit /b 2
if not exist "%AP%\conf\httpd.conf" echo [ERROR] %AP%\conf\httpd.conf not found.& exit /b 2

set "OSSL=openssl"
if exist "%AP%\bin\openssl.exe" set "OSSL=%AP%\bin\openssl.exe"
if exist "%AP%\conf\openssl.cnf" set "OPENSSL_CONF=%AP%\conf\openssl.cnf"
"%OSSL%" version >nul 2>&1
if errorlevel 1 echo [ERROR] openssl.exe not usable (%OSSL%).& exit /b 2
echo Using %OSSL%
"%OSSL%" version

rem ---- 1. lab PKI ------------------------------------------------------------
if not exist "%OUT%" mkdir "%OUT%"
if exist "%OUT%\server.crt" if exist "%OUT%\ca.crt" if exist "%OUT%\server.key" goto have_pki
echo [1/4] Generating ECDSA P-256 CA and server certificate...
"%OSSL%" ecparam -name prime256v1 -genkey -noout -out "%OUT%\ca.key" || exit /b 3
"%OSSL%" req -x509 -new -key "%OUT%\ca.key" -sha256 -days 825 -out "%OUT%\ca.crt" -subj "/C=VN/O=Lab4 Crypto Course/CN=Lab4 Test Root CA" -addext "basicConstraints=critical,CA:TRUE,pathlen:0" -addext "keyUsage=critical,keyCertSign,cRLSign" -addext "subjectKeyIdentifier=hash" || exit /b 3
"%OSSL%" ecparam -name prime256v1 -genkey -noout -out "%OUT%\server.key" || exit /b 3
"%OSSL%" req -new -key "%OUT%\server.key" -out "%OUT%\server.csr" -subj "/C=VN/O=Lab4 Crypto Course/CN=localhost" || exit /b 3
> "%OUT%\server.ext" echo basicConstraints=critical,CA:FALSE
>>"%OUT%\server.ext" echo keyUsage=critical,digitalSignature
>>"%OUT%\server.ext" echo extendedKeyUsage=serverAuth
>>"%OUT%\server.ext" echo subjectAltName=DNS:localhost,IP:127.0.0.1,IP:::1
>>"%OUT%\server.ext" echo subjectKeyIdentifier=hash
>>"%OUT%\server.ext" echo authorityKeyIdentifier=keyid:always
"%OSSL%" x509 -req -in "%OUT%\server.csr" -CA "%OUT%\ca.crt" -CAkey "%OUT%\ca.key" -CAcreateserial -out "%OUT%\server.crt" -days 90 -sha256 -extfile "%OUT%\server.ext" || exit /b 3
del "%OUT%\server.csr" "%OUT%\server.ext" 2>nul
:have_pki
rem copy /b concatenates without the file-name banners that "type a b" would insert
if not exist "%OUT%\fullchain.pem" copy /b "%OUT%\server.crt"+"%OUT%\ca.crt" "%OUT%\fullchain.pem" >nul

rem ---- 2. copy material -------------------------------------------------------
echo [2/4] Copying certificate material to %AP%\conf\tls
if not exist "%AP%\conf\tls" mkdir "%AP%\conf\tls"
copy /y "%OUT%\fullchain.pem" "%AP%\conf\tls\fullchain.pem" >nul || exit /b 4
copy /y "%OUT%\server.key"    "%AP%\conf\tls\server.key"    >nul || exit /b 4
copy /y "%OUT%\ca.crt"        "%AP%\conf\tls\ca.crt"        >nul || exit /b 4
rem private key readable only by Administrators, SYSTEM (service account) and the current user
icacls "%AP%\conf\tls\server.key" /inheritance:r /grant:r "Administrators:F" "SYSTEM:F" "%USERNAME%:R" >nul

rem ---- 3. config --------------------------------------------------------------
echo [3/4] Installing %AP%\conf\extra\lab4-ssl.conf
if not exist "%AP%\conf\extra" mkdir "%AP%\conf\extra"
copy /y "%HERE%apache_lab4_ssl.conf" "%AP%\conf\extra\lab4-ssl.conf" >nul || exit /b 4

rem ---- 4. hook into httpd.conf -------------------------------------------------
set "CONF=%AP%\conf\httpd.conf"
findstr /B /C:"Include conf/extra/lab4-ssl.conf" "%CONF%" >nul 2>&1
if errorlevel 1 call :hook
findstr /B /C:"Include conf/extra/httpd-ssl.conf" "%CONF%" >nul 2>&1
if not errorlevel 1 echo [WARNING] httpd.conf enables the stock httpd-ssl.conf too: comment that line out, otherwise "Listen 443" is duplicated.

echo [4/4] Checking configuration syntax...
"%AP%\bin\httpd.exe" -t
if errorlevel 1 echo [ERROR] Config check failed. Restore the original with: copy /y "%CONF%.lab4.bak" "%CONF%"& exit /b 5

echo.
echo ===== DONE =====
echo Start Apache:   "%AP%\bin\httpd.exe"          (console; Ctrl+C stops)
echo   or as service: "%AP%\bin\httpd.exe" -k install   then   "%AP%\bin\httpd.exe" -k restart
echo Browse:         https://localhost/    (browser warns until the lab CA is trusted - see below)
echo Evidence:       pki_tls\tls_check.bat "%AP%" localhost 443
echo Optional, ONLY on a lab machine: trust the lab CA   certutil -addstore -f ROOT "%OUT%\ca.crt"
echo   and REMOVE it afterwards:                          certutil -delstore ROOT "Lab4 Test Root CA"
echo The files in pki_tls\out are TEST keys: never use them anywhere else.
endlocal
exit /b 0

:hook
if not exist "%CONF%.lab4.bak" copy /y "%CONF%" "%CONF%.lab4.bak" >nul
>>"%CONF%" echo.
>>"%CONF%" echo # --- Lab 4: TLS with ECDSA certificate ---
>>"%CONF%" echo Include conf/extra/lab4-ssl.conf
echo     appended "Include conf/extra/lab4-ssl.conf" to httpd.conf (backup: httpd.conf.lab4.bak)
goto :eof
