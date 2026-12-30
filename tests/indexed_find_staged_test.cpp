#include "../src/indexed_find.h"
#include "../src/indexed_find_policy.h"
#include <algorithm>
#include <cassert>
#include <chrono>
#include <cstdio>
#include <set>
#include <thread>
using namespace cove::indexed;
using Clock=std::chrono::steady_clock;
using namespace std::chrono_literals;
static double Ms(Clock::time_point t){return std::chrono::duration<double,std::milli>(Clock::now()-t).count();}
static std::shared_ptr<const Result> Wait(Find& f,const std::wstring& q,bool full){
    const auto deadline=Clock::now()+5s;
    for(;Clock::now()<deadline;){
        auto r=f.Snapshot(q);
        if(r&&r->status!=Status::Pending&&(!full||(!r->filesPending&&!r->appsPending)))return r;
        std::this_thread::sleep_for(1ms);
    }
    assert(false);return {};
}
static std::shared_ptr<const Find::Fixture> Fixture(bool staged){
    auto f=std::make_shared<Find::Fixture>();
    f->staged=staged;
    f->start={{L"C:\\Fixture\\Notepad.lnk",L"Notepad",false,true,Target::StartApp},
              {L"C:\\Fixture\\NotepadPlus.lnk",L"Notepad Plus",false,true,Target::StartApp}};
    f->apps={{L"fixture-shell-id",L"Notepad Tool",false,true,Target::ShellApp}};
    f->files=[](const std::wstring& q,bool literal,const std::function<bool()>& live){
        const auto until=Clock::now()+140ms;
        while(Clock::now()<until&&live())std::this_thread::sleep_for(2ms);
        if(!live())return Result{Status::Unavailable,{}};
        if(q==L"display")return Result{Status::Unavailable,{}};
        Result r{Status::Ready,{}};
        if(q==L"notepad"||q==L"note"){
            for(int i=0;i<24;++i){
                auto suffix=std::to_wstring(i)+L".txt";
                r.hits.push_back({L"C:\\Fixture\\notepad"+suffix,L"notepad"+suffix});
            }
            // The duplicate must not displace the previously shown shortcut.
            r.hits.push_back({L"C:\\Fixture\\Notepad.lnk",L"Notepad",false,true});
        }else if(q==L"quartz"||literal)r.hits.push_back({L"C:\\Fixture\\quartz.txt",L"quartz.txt"});
        return r;
    };
    return f;
}
static void Compare(const Result& a,const Result& b){
    assert(a.status==b.status&&a.indexUnavailable==b.indexUnavailable&&a.hits.size()==b.hits.size());
    for(size_t i=0;i<a.hits.size();++i)
        assert(a.hits[i].path==b.hits[i].path&&a.hits[i].target==b.hits[i].target);
}
static void SameIds(const Result& first,const Result& final){
    std::set<int> ids;
    for(const auto& h:final.hits)assert(h.row>=0&&ids.insert(h.row).second);
    for(const auto& h:first.hits){
        for(const auto& late:final.hits){
            if(h.path==late.path)assert(h.row==late.row);
            if(h.row==late.row)assert(h.path==late.path&&h.target==late.target);
        }
    }
}
struct Samples{std::vector<double> first,full;};
static void Print(const char* label,const char* variant,Samples s){
    auto pct=[](std::vector<double>& a,size_t p){std::sort(a.begin(),a.end());return a[((a.size()*p+99)/100)-1];};
    printf("%s %s n=%zu first_p50=%.2f first_p95=%.2f full_p50=%.2f full_p95=%.2f ms\n",label,variant,s.first.size(),pct(s.first,50),pct(s.first,95),pct(s.full,50),pct(s.full,95));
}
int main(){
    HWND hwnd=CreateWindowExW(0,L"STATIC",L"",0,0,0,0,0,HWND_MESSAGE,nullptr,GetModuleHandleW(nullptr),nullptr);
    assert(hwnd);
    auto base=Fixture(false),fast=Fixture(true);
    {
        Find f(fast);
        f.Request(L"notepad",hwnd,WM_APP+7);
        auto first=Wait(f,L"notepad",false);
        assert(first->filesPending&&first->status==Status::Ready&&!first->hits.empty()&&first->hits.front().name==L"Notepad");
        f.Invalidate();assert(!f.Snapshot(L"notepad"));
        f.Request(L"notepad",hwnd,WM_APP+7);
        auto pending=f.Snapshot(L"notepad");assert(pending&&pending!=first&&
            (pending->status==Status::Pending||pending->filesPending)); // old partial was not cached
        auto second=Wait(f,L"notepad",false);assert(second->filesPending);
        f.Request(L"note",hwnd,WM_APP+7);
        assert(!f.Snapshot(L"notepad"));
        auto local=Wait(f,L"note",false);assert(local->filesPending);
        auto full=Wait(f,L"note",true);SameIds(*local,*full);
        assert(full->hits.size()==24);
        f.Invalidate();f.Request(L"note",hwnd,WM_APP+7);assert(f.Snapshot(L"note")==full);
        f.Request(L"display",hwnd,WM_APP+7);auto setting=Wait(f,L"display",false);assert(setting->filesPending);
        auto failed=Wait(f,L"display",true);assert(failed->status==Status::Ready&&failed->indexUnavailable);SameIds(*setting,*failed);
        f.Request(L"file notepad",hwnd,WM_APP+7);auto only=Wait(f,L"file notepad",false);assert(!only->filesPending&&only->hits.size()==24);
        f.Request(L"app notepad",hwnd,WM_APP+7);auto apps=Wait(f,L"app notepad",false);assert(!apps->filesPending&&apps->hits.size()==3);
        f.Request(L"contains quartz",hwnd,WM_APP+7);assert(Wait(f,L"contains quartz",false)->hits.size()==1);
        f.Request(L"settings display",hwnd,WM_APP+7);assert(!Wait(f,L"settings display",false)->filesPending);
        f.Request(L"notepad",hwnd,WM_APP+7);auto last=Wait(f,L"notepad",false);assert(last);
        f.Cancel();assert(!f.Snapshot(L"notepad"));
        std::this_thread::sleep_for(160ms);assert(!f.Snapshot(L"notepad"));
    }
    puts("PASS: partial-ready identity, no partial cache, supersession, final-cache reuse, provider failure, source scopes, cancellation");
    const wchar_t* queries[]={L"notepad",L"note",L"display",L"quartz"};
    const char* labels[]={"exact-app","prefix-app","settings-provider-fails","file-only-default"};
    for(size_t k=0;k<4;++k){
        Samples samples[2];
        for(int i=0;i<30;++i){
            std::shared_ptr<const Result> finals[2];
            for(int j=0;j<2;++j){
                const int v=(i+j)%2;
                Find f(v?fast:base); // fresh visit/cache, resident synthetic catalogs in BOTH arms
                auto t=Clock::now();
                f.Request(queries[k],hwnd,WM_APP+7);
                auto first=Wait(f,queries[k],false);samples[v].first.push_back(Ms(t));
                auto full=Wait(f,queries[k],true);samples[v].full.push_back(Ms(t));
                SameIds(*first,*full);finals[v]=full;
                f.Cancel();
            }
            Compare(*finals[0],*finals[1]);
        }
        Print(labels[k],"baseline",samples[0]);Print(labels[k],"staged",samples[1]);fflush(stdout);
    }
    DestroyWindow(hwnd);
    puts("PASS: identical final ranked targets and stable identity across 120 matched trials");
}
