@echo off
setlocal
pushd "%~dp0" || exit /b 1
devtools\bin\vpc.exe /2026 /infested +everything_portal2_licensee -valve_avi /nop4add /mksln infested.sln
set "VPC_RESULT=%ERRORLEVEL%"
popd
if not "%VPC_RESULT%"=="0" exit /b %VPC_RESULT%
pause
endlocal
