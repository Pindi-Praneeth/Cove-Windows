#pragma once
#include <windows.h>
#include <objbase.h>
#include <string>
#include <cstdio>

// Initialized once on the main thread, before any service or window is created.
// A check must never fall back to a person's real data if temporary storage fails.
namespace verification {
inline std::wstring root;
inline bool perf=false,quietPerf=false;
inline ULONGLONG perfStart=0;
inline bool WarmMeasured(){return perfStart && GetTickCount64()-perfStart>=24000;}
inline unsigned long long warmDrawerFrames=0,warmHiddenDrawerFrames=0,warmDrawerFast=0,warmDrawerAmbient=0,warmDrawerStill=0;
inline unsigned long long warmPillFrames=0,warmPillMoving=0,warmPillBars=0,warmPillStill=0;
inline unsigned deferredFindLaunches=0; // never execute an external file in verification
inline bool deferredFindLaunchSuccess=true;
inline unsigned deferredSettingsLaunches=0; // synthetic URI dispatch only, never launch Settings in CI
inline double drawerSubmitMs=0, pillSubmitMs=0; // successful CPU-side presents during verification only
inline unsigned long long drawerFrames=0,pillFrames=0,secondTicks=0;
inline void WritePerf() {
    if(!perf)return;
    wchar_t path[MAX_PATH+1]{};
    auto n=GetEnvironmentVariableW(L"COVE_VERIFY_PERF_COUNTERS",path,MAX_PATH);
    if(!n||n>=MAX_PATH)return;
    HANDLE file=CreateFileW(path,GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
    if(file==INVALID_HANDLE_VALUE)return;
    char json[1024]{};
    int len=snprintf(json,sizeof(json),R"({"drawer_presents":%llu,"pill_presents":%llu,"host_second_ticks":%llu,"media_fixture":"%s","warmup_seconds":24,"postwarm_drawer_presents":%llu,"postwarm_hidden_drawer_presents":%llu,"postwarm_drawer_fast":%llu,"postwarm_drawer_ambient":%llu,"postwarm_drawer_still":%llu,"postwarm_pill_presents":%llu,"postwarm_pill_moving":%llu,"postwarm_pill_bars":%llu,"postwarm_pill_still":%llu})",
        drawerFrames,pillFrames,secondTicks,quietPerf?"media-disabled":"live-system-media",warmDrawerFrames,warmHiddenDrawerFrames,warmDrawerFast,warmDrawerAmbient,warmDrawerStill,warmPillFrames,warmPillMoving,warmPillBars,warmPillStill);
    DWORD written=0;
    if(len>0&&static_cast<size_t>(len)<sizeof(json))WriteFile(file,json,static_cast<DWORD>(len),&written,nullptr);
    CloseHandle(file);
}
inline bool Active() { return !root.empty(); }
inline bool Start() {
    wchar_t temp[MAX_PATH + 1]{}, id[40]{};
    auto n = GetTempPathW(MAX_PATH, temp);
    GUID guid{};
    if (!n || n >= MAX_PATH || FAILED(CoCreateGuid(&guid)) || !StringFromGUID2(guid, id, 40)) return false;
    auto dir = std::wstring(temp) + L"CoveCheck-" + id;
    if (dir.size() + 64 >= MAX_PATH || !CreateDirectoryW(dir.c_str(), nullptr)) return false;
    root = std::move(dir);
    return true;
}
}
