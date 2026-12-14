@echo off
setlocal
cd /d "%~dp0"
for /f "usebackq delims=" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSROOT=%%i"
if not defined VSROOT exit /b 1
call "%VSROOT%\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
set "FLAGS=/nologo /O2 /MT /EHsc /std:c++17 /utf-8 /DUNICODE /D_UNICODE"
if /i "%~1"=="USBCheck" goto usb
rc /nologo Settings.rc || exit /b 1
cl %FLAGS% /DVIEW_APP NV601Viewer.cpp USBCheck.cpp Settings.res /link /MANIFEST:EMBED || exit /b 1
if /i "%~1"=="NV601Viewer" exit /b 0
:usb
cl %FLAGS% USBCheck.cpp /link /MANIFEST:EMBED || exit /b 1
