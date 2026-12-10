@echo off
REM Build and test Lab 5 with x64 MSVC into build_windows_msvc\.
call "%~dp0build_windows.bat" msvc %*
exit /b %errorlevel%
