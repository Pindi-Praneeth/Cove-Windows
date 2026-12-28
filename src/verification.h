#pragma once
#include <windows.h>
#include <objbase.h>
#include <string>
#include <cstdio>

// Initialized once on the main thread, before any service or window is created.
// A check must never fall back to a person's real data if temporary storage fails.
namespace verification {
inline std::wstring root;
inline bool perf=false;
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
    char json[256]{};
    int len=snprintf(json,sizeof(json),R"({"drawer_presents":%llu,"pill_presents":%llu,"host_second_ticks":%llu})",drawerFrames,pillFrames,secondTicks);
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
