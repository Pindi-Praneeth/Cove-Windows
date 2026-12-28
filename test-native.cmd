@echo off
if not exist build mkdir build
setlocal EnableDelayedExpansion
set "objs="
for %%f in (release\obj\*.obj) do if /I not "%%~nxf"=="sys_prefs.obj" if /I not "%%~nxf"=="main.obj" set "objs=!objs! %%f"
          cl /nologo /std:c++20 /O2 /Gw /guard:cf /EHsc /MT /W4 /WX /permissive- /utf-8 /MP5 /DUNICODE /D_UNICODE /DWIN32_LEAN_AND_MEAN /DNOMINMAX  /Isrc /Fo:build\native.obj tests\native.cpp !objs! release\obj\app.res /Fe:build\checks.exe /link /SUBSYSTEM:CONSOLE /OPT:REF /OPT:ICF /guard:cf /CETCOMPAT /DYNAMICBASE /NXCOMPAT  user32.lib gdi32.lib shell32.lib shlwapi.lib ole32.lib oleaut32.lib advapi32.lib dwmapi.lib d2d1.lib d3d11.lib dxgi.lib dxguid.lib dwrite.lib dcomp.lib windowscodecs.lib pdh.lib iphlpapi.lib wlanapi.lib winhttp.lib bthprops.lib powrprof.lib wbemuuid.lib ntdll.lib windowsapp.lib /DEPENDENTLOADFLAG:0x800 /DELAYLOAD:wlanapi.dll /DELAYLOAD:bthprops.cpl /DELAYLOAD:pdh.dll /DELAYLOAD:winhttp.dll /DELAYLOAD:iphlpapi.dll /DELAYLOAD:powrprof.dll delayimp.lib || exit /b 1
build\checks.exe || exit /b 1
