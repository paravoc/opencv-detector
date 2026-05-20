@echo off
setlocal
chcp 65001 >nul

cd /d "%~dp0"

echo [SecureVision] Starting demo build, database bootstrap and application launch...
echo.

powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0scripts\run_demo.ps1" ^
  -Configuration Release ^
  -BootstrapDatabase ^
  -AdminUser postgres ^
  -AdminPassword postgres ^
  -DbHost 127.0.0.1 ^
  -Port 5432

set EXIT_CODE=%ERRORLEVEL%
echo.

if not "%EXIT_CODE%"=="0" (
  echo [SecureVision] Demo launch failed with exit code %EXIT_CODE%.
  pause
  exit /b %EXIT_CODE%
)

echo [SecureVision] Demo finished.
endlocal
