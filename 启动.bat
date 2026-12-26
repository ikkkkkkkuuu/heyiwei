@echo off
cd /d "%~dp0dist"
if not exist "SkinHelper.exe" (
  echo [!] SkinHelper.exe not found. Run build.bat ChinaServer first.
  pause
  exit /b 1
)
start "" "SkinHelper.exe"
