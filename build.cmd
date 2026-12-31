@echo off
setlocal
cd /d "%~dp0"
if not defined RADIO_LIB set "RADIO_LIB=%USERPROFILE%\radioconda\Library"
if not defined VSCMD_VER (
    for /f "usebackq tokens=*" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSROOT=%%i"
)
if defined VSROOT call "%VSROOT%\Common7\Tools\VsDevCmd.bat" -arch=x64 -host_arch=x64
if not defined VSCMD_VER exit /b 1
set "PATH=%RADIO_LIB%\bin;%PATH%"
set "QT_PLUGIN_PATH=%RADIO_LIB%\lib\qt6\plugins"
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_PREFIX_PATH=%RADIO_LIB%" || exit /b 1
cmake --build build || exit /b 1
ctest --test-dir build --output-on-failure || exit /b 1
if /I "%~1"=="--portable" (
    python packaging\windows.py || exit /b 1
)
