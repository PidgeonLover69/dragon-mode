@echo off
rem Tests that need no game and no graphics card. First build.bat, then: tests\run.bat [folder for pictures]
setlocal
cd /d "%~dp0.."
if not exist build\tests mkdir build\tests
cl /nologo /std:c++17 /O2 /EHsc /MT /utf-8 /W3 /DNOMINMAX /DWIN32_LEAN_AND_MEAN /D_CRT_SECURE_NO_WARNINGS /Isrc /Ibuild\shaders /Fobuild\tests\ tests\list_test.cpp src\render\*.cpp /link d3d12.lib dxgi.lib d3dcompiler.lib dxguid.lib /OUT:build\tests\list_test.exe >build\tests\log.txt || (type build\tests\log.txt & exit /b 1)
build\tests\list_test.exe assets\dragon.drg %1 || exit /b 1
build\tests\list_test.exe assets\dragon.drg direct || exit /b 1
cl /nologo /std:c++17 /O2 /EHsc /MT /utf-8 /W3 /DNOMINMAX /DWIN32_LEAN_AND_MEAN /D_CRT_SECURE_NO_WARNINGS /Isrc /Ibuild\shaders /Fobuild\tests\ tests\late_test.cpp src\drawing.cpp src\render\*.cpp /link d3d12.lib dxgi.lib dxguid.lib /OUT:build\tests\late_test.exe >build\tests\log.txt || (type build\tests\log.txt & exit /b 1)
cl /nologo /O2 /MT /LD tests\late_other.cpp /Fobuild\tests\ /link /OUT:build\tests\late_other.dll /IMPLIB:build\tests\late_other.lib >nul || exit /b 1
for %%C in (normal late taken beside foreign) do build\tests\late_test.exe %%C || exit /b 1
