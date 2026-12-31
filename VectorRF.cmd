@echo off
setlocal
cd /d "%~dp0"
if not exist build\VectorRF.exe call build.cmd
if not exist build\VectorRF.exe exit /b 1
if not defined RADIO_LIB set "RADIO_LIB=%USERPROFILE%\radioconda\Library"
set "PATH=%RADIO_LIB%\bin;%PATH%"
set "QT_PLUGIN_PATH=%RADIO_LIB%\lib\qt6\plugins"
if not defined UHD_IMAGES_DIR set "UHD_IMAGES_DIR=%~dp0.local\reference\B220-Images"
start "" "build\VectorRF.exe" %*
