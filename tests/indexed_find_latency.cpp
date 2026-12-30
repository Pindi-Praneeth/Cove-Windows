
#include "../src/indexed_find.h"
#include <cstdio>
#include <chrono>
#include <thread>
#include <cassert>
using namespace cove::indexed;
using Clock=std::chrono::steady_clock;
static double Ms(Clock::time_point t){return std::chrono::duration<double,std::milli>(Clock::now()-t).count();}
static std::shared_ptr<const Result> Wait(Find& f,const std::wstring& q){
    auto end=Clock::now()+std::chrono::seconds(15);
    while(Clock::now()<end){auto r=f.Snapshot(q);if(r&&r->status!=Status::Pending&&!r->filesPending&&!r->appsPending)return r;std::this_thread::sleep_for(std::chrono::milliseconds(2));}
    return {};
}
int main(){
    auto hwnd=CreateWindowExW(0,L"STATIC",L"",0,0,0,0,0,HWND_MESSAGE,nullptr,GetModuleHandleW(nullptr),nullptr);assert(hwnd);
    Find f;
    const wchar_t* queries[]={L"not",L"note",L"notepad",L"cal",L"calc",L"calculator",L"readme",L"settings",L"notepad",L"calculator",L"no-cove-x-716573d817",L"notepad",L"covex716573d817",L"contains notepad",L"app notepad",L"settings display",L"app calculator",L"app notepad",L"file notepad",L"notepad.exe",L"power-shell",L"package.json",L"readme.md",L"data_file",L"文件-示例"};
    for(const auto* q:queries){
        f.Invalidate();auto t=Clock::now();f.Request(q,hwnd,WM_APP+7);auto r=Wait(f,q);
        printf("%ls total_ms=%.1f status=%d rows=%zu\n",q,Ms(t),r?static_cast<int>(r->status):-1,r?r->hits.size():size_t{0});fflush(stdout);
    }
    // Production UI invalidates on typing; emulate closely-spaced input (< debounce).
    f.Cancel();
    auto t=Clock::now();f.Request(L"not",hwnd,WM_APP+7);std::this_thread::sleep_for(std::chrono::milliseconds(35));
    f.Cancel();f.Request(L"note",hwnd,WM_APP+7);std::this_thread::sleep_for(std::chrono::milliseconds(35));
    f.Cancel();f.Request(L"notepad",hwnd,WM_APP+7);auto r=Wait(f,L"notepad");
    assert(!f.Snapshot(L"not")&&!f.Snapshot(L"note"));
    printf("rapid_not_to_notepad total_ms=%.1f rows=%zu\n",Ms(t),r?r->hits.size():size_t{0});
    f.Cancel();DestroyWindow(hwnd);
}
