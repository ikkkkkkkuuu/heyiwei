@echo off
setlocal enabledelayedexpansion
set "ROOT=%~dp0"
set "CONFIG=%~1"
if "%CONFIG%"=="" set "CONFIG=ChinaServer"

set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" (
  echo [!] vswhere.exe not found. Install Visual Studio Build Tools 2022.
  exit /b 1
)
for /f "usebackq tokens=*" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSPATH=%%i"
if not defined VSPATH (
  echo [!] MSVC x64 toolset not found.
  exit /b 1
)
call "%VSPATH%\VC\Auxiliary\Build\vcvars64.bat" >nul

echo [*] Building DLL (%CONFIG% x64) ...
msbuild "%ROOT%src\dll\R3nzSkin.vcxproj" /p:Configuration=%CONFIG% /p:Platform=x64 /m /nologo /v:minimal
if errorlevel 1 exit /b 1

echo [*] Building loader ...
if not exist "%ROOT%build" mkdir "%ROOT%build"
cl /nologo /O2 /std:c++20 /EHsc /DUNICODE /D_UNICODE /Fo"%ROOT%build\\" /Fe"%ROOT%dist\SkinHelper.exe" "%ROOT%src\loader\loader.cpp" /link /SUBSYSTEM:CONSOLE user32.lib shell32.lib advapi32.lib
if errorlevel 1 exit /b 1

echo.
echo [+] Done:
dir /b "%ROOT%dist\SkinHelper.dll" "%ROOT%dist\SkinHelper.exe"
endlocal
