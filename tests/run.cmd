@echo off
setlocal
cd /d "%~dp0.." || exit /b 1
if not exist build\tests mkdir build\tests
cl /nologo /MP /std:c++latest /EHsc /permissive- /utf-8 /Isrc\dll /Fo"build\tests\\" /Fe:build\tests\test_config.exe ^
  tests\test_config.cpp src\dll\ConfigFile.cpp src\dll\Utils.cpp ^
  src\dll\imgui\imgui.cpp src\dll\imgui\imgui_widgets.cpp src\dll\imgui\imgui_draw.cpp src\dll\imgui\imgui_tables.cpp
if errorlevel 1 exit /b 1
build\tests\test_config.exe || exit /b 1
python -B -m unittest discover -s tests -p "test_*.py" -v || exit /b 1
