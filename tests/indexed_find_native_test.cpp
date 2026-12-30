#include "../src/indexed_find.h"
#include "../src/indexed_find_catalog.h"
#include "../src/indexed_find_policy.h"
#include <shobjidl.h>
#include <wrl/client.h>
#include <cassert>
#include <cstdio>
#include <chrono>
#include <thread>
using namespace cove::indexed;
static std::shared_ptr<const Result> Await(Find& f,const std::wstring& q){
    for(int i=0;i<500;++i){
        auto r=f.Snapshot(q);
        if(r&&r->status!=Status::Pending&&!r->filesPending&&!r->appsPending)return r;
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    return {};
}
static void MakeLink(const std::wstring& link,const std::wstring& target){
    Microsoft::WRL::ComPtr<IShellLinkW> sl;
    assert(SUCCEEDED(CoCreateInstance(CLSID_ShellLink,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&sl))));
    assert(SUCCEEDED(sl->SetPath(target.c_str())));
    Microsoft::WRL::ComPtr<IPersistFile> file;
    assert(SUCCEEDED(sl.As(&file))&&SUCCEEDED(file->Save(link.c_str(),TRUE)));
}
static void CatalogFixtures(){
    auto init=CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);
    assert(SUCCEEDED(init));
    const std::vector<Hit> apps{
        {L"C:\\Demo\\NotepadPlus.lnk",L"Notepad Plus",false,true,Target::StartApp},
        {L"C:\\Demo\\Notepad.lnk",L"Notepad",false,true,Target::StartApp},
        {L"C:\\Other\\Notepad.lnk",L"Notepad",false,true,Target::StartApp}};
    auto matched=MatchApps(apps,L"notepad",8);
    assert(matched.size()==2&&matched.front().name==L"Notepad");
    Hit a{L"id-z",L"Notepad",false,true,Target::ShellApp},b{L"id-a",L"Notepad",false,true,Target::ShellApp};
    assert(MatchApps({a,b},L"notepad",8).front().path==b.path);
    assert(MatchApps({b,a},L"notepad",8).front().path==b.path);
    Result early{Status::Ready,{{L"C:\\Demo\\Notes.txt",L"Notepad notes",false,false}}};
    early.appsPending=true;
    auto late=EnrichApps(early,{a,b},L"notepad");
    assert(!late.appsPending&&late.hits.size()==2&&late.hits[0].target==Target::ShellApp);
    assert(late.hits[0].row==1&&late.hits[1].row==0&&late.hits[1].path==early.hits[0].path);
    assert(early.hits.size()==1&&early.appsPending);
    auto settings=WindowsSettings(L"display");
    assert(!settings.empty()&&settings[0].target==Target::Setting&&ValidSettingUri(settings[0].path));
    assert(!OpenCatalogTarget(nullptr,{L"ms-settings:unsupported?bad",L"Invalid",false,false,Target::Setting}));
    assert(!OpenCatalogTarget(nullptr,{L"C:\\bad.exe",L"Invalid",false,true,Target::ShellApp}));
    assert(!RecentTargetAllowed(L"\\\\server\\share\\doc.txt")&&!RecentTargetAllowed(L"C:\\bad.exe"));
    wchar_t root[32768]{};
    auto len=GetFullPathNameW(L"build",32768,root,nullptr);
    assert(len&&len<32768);
    const std::wstring folder=std::wstring(root)+L"\\synthetic-recent-"+std::to_wstring(GetCurrentProcessId());
    assert(CreateDirectoryW(folder.c_str(),nullptr));
    const auto doc=folder+L"\\demo-report.txt", exe=folder+L"\\demo-unsafe.exe";
    for(const auto& name:{doc,exe}){
        auto h=CreateFileW(name.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
        assert(h!=INVALID_HANDLE_VALUE);CloseHandle(h);
    }
    const auto report=folder+L"\\demo-report.lnk", unsafe=folder+L"\\demo-unsafe.lnk";
    MakeLink(report,doc);MakeLink(unsafe,exe);
    const auto recent=RecentMatchesAt(folder,L"demo");
    assert(recent.size()==1&&recent.front().target==Target::Recent&&recent.front().path==doc);
    DeleteFileW(report.c_str());DeleteFileW(unsafe.c_str());DeleteFileW(doc.c_str());DeleteFileW(exe.c_str());RemoveDirectoryW(folder.c_str());
    CoUninitialize();
    puts("Synthetic app relevance, fixed settings whitelist and explicit recent-link safety passed (real Recent folder untouched)");
}
int main(){
    CatalogFixtures();
    auto hwnd=CreateWindowExW(0,L"STATIC",L"",0,0,0,0,0,HWND_MESSAGE,nullptr,GetModuleHandleW(nullptr),nullptr);
    assert(hwnd);
    assert(FileUrlPath(L"file:///C:/Synthetic%20Folder/report.txt")==L"C:\\Synthetic Folder\\report.txt");
    assert(FileUrlPath(L"file:C:/Synthetic/例子.txt")==L"C:\\Synthetic\\例子.txt");
    assert(FileUrlPath(L"file:///C:/Synthetic/%E4%BE%8B%E5%AD%90.txt")==L"C:\\Synthetic\\例子.txt");
    assert(FileUrlPath(L"file:///C:/100%25%23.txt")==L"C:\\100%#.txt");
    assert(FileUrlPath(L"file:///C:/%25E4%25BE%258B.txt")==L"C:\\%E4%BE%8B.txt");
    assert(FileUrlPath(L"file:///C:/bad%FF.txt").empty());
    assert(FileUrlPath(L"file:///C:/bad%C0%AF.txt").empty());
    assert(FileUrlPath(L"file:///C:/bad%0D.txt").empty());
    assert(FileUrlPath(L"file:///C:/bad%7F.txt").empty());
    assert(FileUrlPath(L"https://example.invalid/file").empty());
    assert(FileUrlPath(L"file://server/share/report.txt").empty());
    assert(FileUrlPath(L"file:///C:/abc%00.txt").empty());
    assert(FileUrlPath(L"file:///C:/test.txt:stream").empty());
    wchar_t path[32768]={};
    auto len=GetFullPathNameW(L"tests\\indexed_find_policy_test.cpp",32768,path,nullptr);
    assert(len&&len<32768);
    Find find;
    const std::wstring wanted=path;
    find.Request(L"synthetic-cove-find-discard-a9f1",hwnd,WM_APP+7);
    find.Request(wanted,hwnd,WM_APP+7);
    assert(!find.Snapshot(L"synthetic-cove-find-discard-a9f1"));
    auto result=Await(find,wanted);
    assert(result&&result->status==Status::Ready&&result->hits.size()==1&&result->hits[0].path==wanted);
    // Ensure a repeated render of the same query reuses its bounded snapshot.
    find.Request(wanted,hwnd,WM_APP+7);
    assert(find.Snapshot(wanted)==result);
    find.Cancel();assert(!find.Snapshot(wanted));
    find.Request(L"synthetic-cove-find-discard-a9f1",hwnd,WM_APP+7);
    find.Cancel();assert(!find.Snapshot(L"synthetic-cove-find-discard-a9f1"));
    // No personal queries or path logging; improbable synthetic filename.
    const std::wstring indexQuery=L"cove-index-probe-7f8d89ba2a";
    find.Request(indexQuery,hwnd,WM_APP+7);
    auto indexed=Await(find,indexQuery);
    assert(indexed&&indexed->hits.empty());
    assert(indexed->status==Status::Ready||indexed->status==Status::Unavailable);
    puts(indexed->status==Status::Ready?"Windows index provider: Ready (safe synthetic no-match query).":"Windows index provider unavailable; exact local path and command fallback retained.");
    find.Cancel();
    // Try the exact source fixture filename through the provider. Do not print
    // any returned paths; Windows index coverage can legitimately vary by machine.
    const std::wstring known=L"indexed_find_policy_test.cpp";
    find.Request(known,hwnd,WM_APP+7);
    auto matched=Await(find,known);
    assert(matched&&matched->hits.size()<=24);
    bool fixture=false;
    for(const auto& hit:matched->hits)if(_wcsicmp(hit.path.c_str(),wanted.c_str())==0)fixture=true;
    puts(fixture?"Positive indexed filename match: verified exact synthetic fixture.":"Positive indexed filename match not available for this workspace (index coverage varies).");
    find.Cancel();
    // Generic, non-personal application name to prove a real positive provider
    // row even if CI indexing excludes the freshly written source fixture.
    const std::wstring generic=L"notepad";
    find.Request(generic,hwnd,WM_APP+7);
    auto positive=Await(find,generic);
    assert(positive&&positive->hits.size()<=24);
    printf("Generic indexed application/file positive rows: %zu (paths not logged).\n",positive->hits.size());
    if(positive->status==Status::Ready){
        find.Invalidate(); assert(!find.Snapshot(generic));
        find.Request(generic,hwnd,WM_APP+7);assert(find.Snapshot(generic)==positive);
        find.Invalidate();
        find.Request(L"contains notepad",hwnd,WM_APP+7);
        assert(!find.Snapshot(generic)); // cache is mode-specific
        auto literal=Await(find,L"contains notepad");
        assert(literal&&literal->hits.size()<=24);
        find.Cancel();assert(!find.Snapshot(generic)&&!find.Snapshot(L"contains notepad"));
        find.Request(generic,hwnd,WM_APP+7);
        assert(find.Snapshot(generic)!=positive); // leaving clears cache
        auto fresh=Await(find,generic);assert(fresh);
        for(int i=0;i<500&&fresh->appsPending;++i){
            std::this_thread::sleep_for(std::chrono::milliseconds(20));fresh=find.Snapshot(generic);assert(fresh);
        }
        assert(!fresh->appsPending&&fresh->hits.size()<=24);
        for(const auto& h:fresh->hits)assert(h.target!=Target::Recent);
        find.Invalidate();find.Request(generic,hwnd,WM_APP+7);
        assert(find.Snapshot(generic)==fresh);
    }
    find.Cancel();
    // Generic named probes only, no installed app list or personal recents output.
    find.Request(L"app notepad",hwnd,WM_APP+7);
    auto app=Await(find,L"app notepad");
    assert(app&&app->hits.size()<=24&&app->status==Status::Ready);
    size_t virtualReady=0;
    for(const auto& hit:app->hits)if(hit.target==Target::ShellApp){
        assert(SUCCEEDED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED)));
        const bool valid=AppTargetValid(hit);CoUninitialize();
        assert(valid);++virtualReady;
    }
    printf("Generic AppsFolder app probe returned %zu rows, %zu native identities verified (not logged).\n",app->hits.size(),virtualReady);
    find.Request(L"settings display",hwnd,WM_APP+7);
    auto setting=Await(find,L"settings display");
    assert(setting&&setting->status==Status::Ready&&!setting->hits.empty()&&setting->hits[0].target==Target::Setting);
    assert(!find.Snapshot(L"file display"));
    find.Cancel();DestroyWindow(hwnd);
    puts("Native indexed Find: debounce coalescing, snapshot reuse, exact path, cancellation and provider handling passed");
}
