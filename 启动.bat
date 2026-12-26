@echo off
set "DIR=%~dp0"
if not exist "%DIR%SkinHelper.exe" if exist "%DIR%dist\SkinHelper.exe" set "DIR=%DIR%dist\"
if not exist "%DIR%SkinHelper.exe" (
  echo [!] SkinHelper.exe not found.
  pause
  exit /b 1
)
start "" "%DIR%SkinHelper.exe"
