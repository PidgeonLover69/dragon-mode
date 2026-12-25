@echo off
rem Builds DragonMode.asi with the Visual Studio 2022 C++ tools (or newer) and the Windows SDK. See README.md.
setlocal EnableExtensions
cd /d "%~dp0"
where cl >nul 2>&1
if not errorlevel 1 goto have_cl
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
for /f "usebackq delims=" %%I in (`""%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath"`) do call "%%I\VC\Auxiliary\Build\vcvars64.bat" >nul
where cl >nul 2>&1
if errorlevel 1 echo The Visual Studio C++ tools were not found.& exit /b 1
:have_cl
if not exist build\shaders mkdir build\shaders
for %%S in (surface_vertex:vs_5_1:kSurfaceVertex surface_pixel:ps_5_1:kSurfacePixel depth_vertex:vs_5_1:kDepthVertex lamp_vertex:vs_5_1:kLampVertex lamp_pixel:ps_5_1:kLampPixel) do for /f "tokens=1-3 delims=:" %%a in ("%%S") do (
  fxc /nologo /O3 /Qstrip_debug /Qstrip_reflect /T %%b /E %%a /Vn %%c /Fh build\shaders\%%a.h src\render\dragon.hlsl >nul || exit /b 1
)
lib /nologo /machine:x64 /def:sdk\loader.def /out:build\loader.lib >nul || exit /b 1
rc /nologo /fo build\version.res src\version.rc || exit /b 1
set "OPT=/nologo /std:c++17 /O2 /GL /Gw /Gy /EHsc /MT /utf-8 /W4 /wd4324 /wd4127 /DNOMINMAX /DWIN32_LEAN_AND_MEAN /D_CRT_SECURE_NO_WARNINGS /Isdk /Isrc /Ibuild\shaders /Fobuild\ /MP4"
cl %OPT% /LD src\*.cpp src\render\*.cpp /link /LTCG /OPT:REF /OPT:ICF /DEBUG:NONE /Brepro /emittoolversioninfo:no build\version.res build\loader.lib user32.lib /OUT:build\DragonMode.asi /IMPLIB:build\DragonMode.lib || exit /b 1
echo Built build\DragonMode.asi
