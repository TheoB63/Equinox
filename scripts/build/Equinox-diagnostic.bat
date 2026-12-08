@echo off
cd /d "%~dp0"
echo Launching Equinox. Output will be saved to Equinox-diagnostic.log.
echo Please wait until the application exits.
EquinoxApp.exe > Equinox-diagnostic.log 2>&1
echo.
echo Exit code: %ERRORLEVEL%
echo Share Equinox-diagnostic.log for troubleshooting.
pause
