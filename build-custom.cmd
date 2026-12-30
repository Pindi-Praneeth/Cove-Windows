@echo off
if not exist release\obj mkdir release\obj
          rc /nologo /fo release\obj\app.res res\app.rc || exit /b 1
          cl /nologo /std:c++20 /O2 /Gw /guard:cf /EHsc /MT /W4 /WX /permissive- /utf-8 /MP3 /DUNICODE /D_UNICODE /DWIN32_LEAN_AND_MEAN /DNOMINMAX /Fo:release\obj\ src\*.cpp release\obj\app.res /Fe:release\Cove.exe /link /SUBSYSTEM:WINDOWS /OPT:REF /OPT:ICF /guard:cf /CETCOMPAT /DYNAMICBASE /NXCOMPAT /MANIFEST:NO user32.lib gdi32.lib shell32.lib shlwapi.lib ole32.lib oleaut32.lib advapi32.lib dwmapi.lib d2d1.lib d3d11.lib dxgi.lib dxguid.lib dwrite.lib dcomp.lib windowscodecs.lib pdh.lib iphlpapi.lib wlanapi.lib winhttp.lib bthprops.lib powrprof.lib wbemuuid.lib ntdll.lib windowsapp.lib /DEPENDENTLOADFLAG:0x800 /DELAYLOAD:wlanapi.dll /DELAYLOAD:bthprops.cpl /DELAYLOAD:pdh.dll /DELAYLOAD:winhttp.dll /DELAYLOAD:iphlpapi.dll /DELAYLOAD:powrprof.dll delayimp.lib || exit /b 1

