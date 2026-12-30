#include "indexed_find.h"
#include "indexed_find_policy.h"
#include "indexed_find_catalog.h"
#include <oleauto.h>
#include <shellapi.h>
#include <shlwapi.h>
#include <wrl/client.h>
#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>

namespace cove::indexed {
std::wstring FileUrlPath(const std::wstring& url){
    // Parse actual file URLs, not localized display paths or remote namespaces.
    if(url.size()<6||url.size()>32760||_wcsnicmp(url.c_str(),L"file:",5)!=0||
        url.find(L'\0')!=url.npos||url.find(L"%00")!=url.npos)return {};
    // Windows Search can return raw Unicode or escaped UTF-8 file URLs.
    // PathCreateFromUrlW decodes legacy %xx escapes but not UTF-8 sequences.
    // Decode only contiguous high-byte escapes that form valid UTF-8, leaving
    // ASCII escapes (%20, %25, %23, etc.) for the Shell parser exactly once.
    const auto hex=[](wchar_t c)->int{
        if(c>=L'0'&&c<=L'9')return c-L'0';
        if(c>=L'a'&&c<=L'f')return c-L'a'+10;
        if(c>=L'A'&&c<=L'F')return c-L'A'+10;
        return -1;
    };
    const auto byteAt=[&](size_t i)->int{
        if(i+2>=url.size()||url[i]!=L'%')return -1;
        const auto hi=hex(url[i+1]),lo=hex(url[i+2]);
        return hi>=0&&lo>=0?hi*16+lo:-1;
    };
    std::wstring normalized;
    normalized.reserve(url.size());
    for(size_t i=0;i<url.size();){
        if(byteAt(i)<128){normalized+=url[i++];continue;}
        std::string bytes;
        for(int v=byteAt(i);v>=128;v=byteAt(i)){
            bytes+=static_cast<char>(v);i+=3;
        }
        const int len=static_cast<int>(bytes.size());
        const int count=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,bytes.data(),len,nullptr,0);
        if(count<=0)return {}; // malformed UTF-8 must not become another local name
        std::wstring unicode(static_cast<size_t>(count),L'\0');
        if(MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,bytes.data(),len,unicode.data(),count)==count)
            normalized+=unicode;
        else return {};
    }
    wchar_t path[32768]={};
    DWORD chars=static_cast<DWORD>(std::size(path));
    if(FAILED(PathCreateFromUrlW(normalized.c_str(),path,&chars,0)))return {};
    std::wstring local(path);
    return LocalPath(local)?local:std::wstring{};
}
namespace {
using Microsoft::WRL::ComPtr;
struct Variant : VARIANT {
    Variant(){VariantInit(this);}
    explicit Variant(const wchar_t* s):Variant(){vt=VT_BSTR;bstrVal=SysAllocString(s);}
    explicit Variant(long n):Variant(){vt=VT_I4;lVal=n;}
    ~Variant(){VariantClear(this);}
    Variant(const Variant&)=delete;
    Variant& operator=(const Variant&)=delete;
};
bool Invoke(IDispatch* obj,const wchar_t* name,WORD flags,VARIANT* ret=nullptr,VARIANT* args=nullptr,UINT count=0){
    if(!obj)return false;
    DISPID id=0;
    auto n=const_cast<LPOLESTR>(name);
    if(FAILED(obj->GetIDsOfNames(IID_NULL,&n,1,LOCALE_USER_DEFAULT,&id)))return false;
    DISPID put=DISPID_PROPERTYPUT;
    DISPPARAMS params{args,flags==DISPATCH_PROPERTYPUT?&put:nullptr,count,flags==DISPATCH_PROPERTYPUT?1u:0u};
    EXCEPINFO ex{};
    auto hr=obj->Invoke(id,IID_NULL,LOCALE_USER_DEFAULT,flags,&params,ret,&ex,nullptr);
    SysFreeString(ex.bstrSource);SysFreeString(ex.bstrDescription);SysFreeString(ex.bstrHelpFile);
    return SUCCEEDED(hr);
}
ComPtr<IDispatch> Dispatch(const VARIANT& v){
    ComPtr<IDispatch> obj;
    if(v.vt==VT_DISPATCH&&v.pdispVal)obj=v.pdispVal;
    else if(v.vt==VT_UNKNOWN&&v.punkVal)v.punkVal->QueryInterface(IID_PPV_ARGS(&obj));
    return obj;
}
ComPtr<IDispatch> Create(const wchar_t* prog){
    CLSID clsid{};
    ComPtr<IDispatch> obj;
    if(SUCCEEDED(CLSIDFromProgID(prog,&clsid)))CoCreateInstance(clsid,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&obj));
    return obj;
}
std::wstring Value(IDispatch* fields,long index){
    Variant key(index),item,value;
    if(!Invoke(fields,L"Item",DISPATCH_PROPERTYGET,&item,&key,1))return {};
    auto field=Dispatch(item);
    if(!Invoke(field.Get(),L"Value",DISPATCH_PROPERTYGET,&value)||value.vt!=VT_BSTR||!value.bstrVal)return {};
    return {value.bstrVal,SysStringLen(value.bstrVal)};
}
bool CheckLocal(const std::wstring& p,DWORD& attrs){
    if(!LocalPath(p))return false;
    const wchar_t root[]={p[0],L':',L'\\',0};
    const auto drive=GetDriveTypeW(root);
    if(drive!=DRIVE_FIXED&&drive!=DRIVE_REMOVABLE&&drive!=DRIVE_CDROM&&drive!=DRIVE_RAMDISK)return false;
    attrs=GetFileAttributesW(p.c_str());
    return attrs!=INVALID_FILE_ATTRIBUTES;
}
bool AddHit(Result& r,std::wstring path,std::wstring name){
    DWORD attrs{};
    if(!CheckLocal(path,attrs))return false;
    if(std::any_of(r.hits.begin(),r.hits.end(),[&](const Hit& h){return _wcsicmp(h.path.c_str(),path.c_str())==0;}))return false;
    if(name.empty()){
        auto pos=path.find_last_of(L'\\');
        name=pos==path.size()-1?path:path.substr(pos+1);
    }
    const bool dir=(attrs&FILE_ATTRIBUTE_DIRECTORY)!=0;
    auto dot=name.find_last_of(L'.');
    auto ext=dot==name.npos?L"":name.substr(dot);
    bool app=!dir&&(_wcsicmp(ext.c_str(),L".lnk")==0||_wcsicmp(ext.c_str(),L".exe")==0);
    if(app&&_wcsicmp(ext.c_str(),L".lnk")==0)name.erase(dot);
    r.hits.push_back({std::move(path),std::move(name),dir,app});
    return true;
}
template<class Current> Result IndexedOnly(const std::wstring& q,bool literal,Current current){
    Result r{Status::Ready,{}};
    auto sql=Sql(q,literal);
    if(sql.empty()||!current())return r;
    auto conn=Create(L"ADODB.Connection");
    if(!conn){r.status=Status::Unavailable;return r;}
    Variant timeout(3L);
    Invoke(conn.Get(),L"ConnectionTimeout",DISPATCH_PROPERTYPUT,nullptr,&timeout,1);
    Invoke(conn.Get(),L"CommandTimeout",DISPATCH_PROPERTYPUT,nullptr,&timeout,1);
    Variant cs(L"Provider=Search.CollatorDSO.1;Extended Properties='Application=Windows';");
    if(!current()||!Invoke(conn.Get(),L"Open",DISPATCH_METHOD,nullptr,&cs,1)){
        r.status=Status::Unavailable;return r;
    }
    Variant statement(sql.c_str()),rsValue;
    if(!current()||!Invoke(conn.Get(),L"Execute",DISPATCH_METHOD,&rsValue,&statement,1)){
        Invoke(conn.Get(),L"Close",DISPATCH_METHOD);
        r.status=Status::Unavailable;return r;
    }
    auto rs=Dispatch(rsValue);
    Variant fieldsValue;
    if(!Invoke(rs.Get(),L"Fields",DISPATCH_PROPERTYGET,&fieldsValue)){
        r.status=Status::Unavailable;return r;
    }
    auto fields=Dispatch(fieldsValue);
    for(int row=0;row<64&&r.hits.size()<kMaxResults&&current();++row){
        Variant eof;
        if(!Invoke(rs.Get(),L"EOF",DISPATCH_PROPERTYGET,&eof)||eof.vt!=VT_BOOL||eof.boolVal)break;
        AddHit(r,FileUrlPath(Value(fields.Get(),0)),Value(fields.Get(),1));
        if(!Invoke(rs.Get(),L"MoveNext",DISPATCH_METHOD))break;
    }
    Invoke(rs.Get(),L"Close",DISPATCH_METHOD);
    Invoke(conn.Get(),L"Close",DISPATCH_METHOD);
    return r;
}

using Catalog=std::shared_ptr<const std::vector<Hit>>;
void Merge(std::vector<Hit>& into,std::vector<Hit> source){
    for(auto& hit:source){
        const bool duplicate=std::any_of(into.begin(),into.end(),[&](const Hit& old){
            return _wcsicmp(old.path.c_str(),hit.path.c_str())==0||
                (old.application&&hit.application&&_wcsicmp(old.name.c_str(),hit.name.c_str())==0);
        });
        if(!duplicate)into.push_back(std::move(hit));
    }
}
int Category(const Hit& hit){
    return hit.application?0:hit.target==Target::Setting?1:2;
}
void Rank(Result& r,const std::wstring& q){
    if(r.hits.size()>1){
        const NameQuery pattern(q);
        struct Row {int rank;Hit* hit;};
        std::vector<Row> order;
        order.reserve(r.hits.size());
        for(auto& hit:r.hits)order.push_back({pattern.RankFolded(Fold(hit.name)),&hit});
        std::stable_sort(order.begin(),order.end(),[](const Row& a,const Row& b){
            return a.rank!=b.rank?a.rank<b.rank:Category(*a.hit)<Category(*b.hit);
        });
        std::vector<Hit> sorted;
        sorted.reserve((std::min)(order.size(),size_t{kMaxResults}));
        for(const auto& row:order){
            if(sorted.size()==kMaxResults)break;
            sorted.push_back(std::move(*row.hit));
        }
        r.hits=std::move(sorted);
    }
}
void AssignRows(Result& r){
    for(const auto& hit:r.hits)if(hit.row>=r.nextRow)r.nextRow=hit.row+1;
    for(auto& hit:r.hits)if(hit.row<0)hit.row=r.nextRow++;
}
template<class Current,class Early,class Files> Result Search(const std::wstring& q,Mode mode,Current current,Catalog& start,Catalog& allApps,Early early,Files fileSearch){
    Result r{Status::Ready,{}};
    if(LocalPath(q)){
        if(mode==Mode::Default||mode==Mode::Files||mode==Mode::Literal)AddHit(r,q,{});
        return r;
    }
    if(mode==Mode::Settings){r.hits=WindowsSettings(q);return r;}
    const bool resident=mode==Mode::Apps&&start&&allApps;
    const HRESULT hr=resident?S_OK:CoInitializeEx(nullptr,COINIT_MULTITHREADED);
    if(FAILED(hr)){
        if(mode==Mode::Default){r.hits=WindowsSettings(q);r.indexUnavailable=true;}
        if(r.hits.empty())r.status=Status::Unavailable;
        return r;
    }
    struct Uninit{bool active;~Uninit(){if(active)CoUninitialize();}} uninit{!resident};
    if(mode==Mode::Recent){r.hits=RecentFiles(q,current);return r;}
    if(mode==Mode::Default||mode==Mode::Apps){
        // App-only and blended searches prefer the same Start shortcut; the shell catalog fills missing names.
        if(!start)start=std::make_shared<const std::vector<Hit>>(StartApps(current));
        if(!current())return r;
        Merge(r.hits,MatchApps(*start,q,mode==Mode::Apps?12:8));
        if(mode==Mode::Apps&&allApps)Merge(r.hits,MatchApps(*allApps,q,12));
    }
    if(mode==Mode::Default){
        Merge(r.hits,WindowsSettings(q));
        // A warm catalog may be used immediately. Cold results arrive later.
        if(allApps)Merge(r.hits,MatchApps(*allApps,q,8));
    }
    if(mode==Mode::Default||mode==Mode::Files||mode==Mode::Literal){
        // Publish useful local matches while the file provider is still outstanding.
        // Rank a COPY so the full candidate pool survives this display cap.
        if(mode==Mode::Default&&!r.hits.empty()){
            AssignRows(r);
            Result first=r;
            first.filesPending=true;
            Rank(first,q);
            early(std::move(first));
        }
        if(!current())return r;
        auto files=fileSearch(q,mode==Mode::Literal,current);
        r.indexUnavailable=files.status==Status::Unavailable;
        Merge(r.hits,std::move(files.hits));
        if(r.indexUnavailable&&r.hits.empty())r.status=Status::Unavailable;
    }
    AssignRows(r);
    Rank(r,q);
    return r;
}
}

Result EnrichApps(Result first,const std::vector<Hit>& apps,const std::wstring& query){
    first.appsPending=false;
    AssignRows(first);
    const auto count=first.hits.size();
    Merge(first.hits,MatchApps(apps,query,8));
    if(first.hits.size()==count)return first;
    // IDs are allocated before re-ranking; an old Enter can only resolve
    // to the same hit, never a packaged app which took its previous slot.
    AssignRows(first);
    first.status=Status::Ready;
    Rank(first,query);
    return first;
}

struct Find::State{
    std::mutex mutex;
    std::condition_variable cv;
    struct Cached {
        std::wstring query;
        Mode mode;
        std::chrono::steady_clock::time_point ready;
        std::shared_ptr<const Result> result;
    };
    std::deque<Cached> cache;
    Catalog startApps,allApps;
    std::wstring query;
    Mode mode=Mode::Default;
    uint64_t generation=0;
    bool running=false;
    HWND notify=nullptr;
    UINT message=0;
    std::shared_ptr<const Result> result;
    std::chrono::steady_clock::time_point changed;
    bool discovering=false,cancelled=false;
#ifdef COVE_FIND_FIXTURE
    std::shared_ptr<const Find::Fixture> fixture;
#endif

    // Caller holds mutex. Only the first eligible search in a visit needs
    // this worker. Never block the file provider behind shell enumeration.
    static void Discover(const std::shared_ptr<State>& s) {
        if(s->allApps||s->discovering||s->cancelled)return;
        s->discovering=true;
        try{
            std::thread([s]{
                Catalog catalog;
                const HRESULT hr=CoInitializeEx(nullptr,COINIT_MULTITHREADED);
                if(SUCCEEDED(hr)){
                    try{
                        auto current=[&]{std::lock_guard guard(s->mutex);return !s->cancelled;};
                        if(current())catalog=std::make_shared<const std::vector<Hit>>(ShellApps(current));
                    }catch(...){}
                    CoUninitialize();
                }
                std::lock_guard guard(s->mutex);
                s->discovering=false;
                if(!s->cancelled){
                    s->allApps=std::move(catalog);
                    std::erase_if(s->cache,[](const Cached& e){return e.result->appsPending;});
                }
                s->cv.notify_all();
            }).detach();
        }catch(...){s->discovering=false;}
    }
    void Publish(Result next){
        result=std::make_shared<Result>(std::move(next));
        if(result->status==Status::Ready&&!result->filesPending&&!result->appsPending&&!LocalPath(query)&&mode!=Mode::Recent){
            size_t chars=0;
            for(const auto& hit:result->hits)chars+=hit.path.size()+hit.name.size();
            if(chars<=32768){
                while(cache.size()>=kCacheEntries)cache.pop_front();
                cache.push_back({query,mode,std::chrono::steady_clock::now(),result});
            }
        }
        if(notify)PostMessageW(notify,message,0,0);
    }
};
Find::~Find(){Cancel();}
void Find::Invalidate(){
    if(!state_)return;
    auto s=state_;
    std::lock_guard l(s->mutex);
    if(s->query.empty()&&!s->result&&!s->notify)return; // no needless generation/condition wake
    ++s->generation;s->query.clear();s->notify=nullptr;s->result.reset();
    s->cv.notify_all();
}
void Find::Cancel(){
    if(!state_)return;
    auto s=std::move(state_);
    std::lock_guard l(s->mutex);
    s->cancelled=true;
    s->cache.clear();s->startApps.reset();s->allApps.reset();
    if(s->query.empty()&&!s->result&&!s->notify)return;
    ++s->generation;s->query.clear();s->notify=nullptr;s->result.reset();
    s->cv.notify_all();
}
std::shared_ptr<const Result> Find::Snapshot(const std::wstring& raw)const{
    if(!state_)return {};
    const auto q=QueryView(raw);
    const auto mode=SearchMode(raw);
    std::lock_guard l(state_->mutex);
    return state_->query==q&&state_->mode==mode?state_->result:nullptr;
}
void Find::Request(const std::wstring& raw,HWND hwnd,UINT msg){
    const auto q=QueryView(raw);
    if(!Eligible(q)||!hwnd){Invalidate();return;}
    const auto mode=SearchMode(raw);
    if(!state_){
        state_=std::make_shared<State>();
#ifdef COVE_FIND_FIXTURE
        state_->fixture=fixture_;
        if(fixture_){
            state_->startApps=std::make_shared<const std::vector<Hit>>(fixture_->start);
            state_->allApps=std::make_shared<const std::vector<Hit>>(fixture_->apps);
        }
#endif
    }
    auto s=state_;
    std::lock_guard l(s->mutex);
    if(s->query==q&&s->mode==mode&&s->notify==hwnd&&s->message==msg)return;
    s->query=q;s->mode=mode;s->notify=hwnd;s->message=msg;++s->generation;
    s->changed=std::chrono::steady_clock::now();
    s->result.reset();
    // Tiny visit-local cache makes backspacing/repeating a prefix immediate.
    // Exact paths are always checked anew.
    std::erase_if(s->cache,[&](const State::Cached& e){
        return s->changed-e.ready>std::chrono::seconds(kCacheSeconds);
    });
    if(!LocalPath(s->query)&&mode!=Mode::Recent){
        auto match=std::find_if(s->cache.begin(),s->cache.end(),[&](const State::Cached& e){
            return e.query==s->query&&e.mode==s->mode;
        });
        if(match!=s->cache.end()){
            s->result=match->result;
            s->cv.notify_all(); // supersede any in-flight lookup
            if(!s->result->appsPending)return;
        }
    }
    if(!s->result)s->result=std::make_shared<Result>(Result{Status::Pending,{}});
    s->cv.notify_all();
    if(s->running)return;
    s->running=true;
    try{
        std::thread([s]{
            std::unique_lock lock(s->mutex);
            while(!s->query.empty()&&s->result){
                const auto g=s->generation;
                auto changed=[&]{return !SameGeneration(g,s->generation);};
                const auto mode=s->mode;
                if(s->result->status==Status::Pending){
                    const bool direct=LocalPath(s->query);
                    const auto delay=DebounceMs(mode,direct,s->startApps&&s->allApps);
                    // Resident default-mode matching is bounded CPU work. Debounce
                    // only the expensive file provider; cold catalog discovery
                    // still waits as before, avoiding shell work on every key.
                    bool immediateLocal=mode==Mode::Default&&!direct&&s->startApps&&s->allApps;
#ifdef COVE_FIND_FIXTURE
                    if(s->fixture&&!s->fixture->staged)immediateLocal=false;
#endif
                    const auto deadline=s->changed+std::chrono::milliseconds(delay);
                    if(!immediateLocal&&delay&&s->cv.wait_until(lock,deadline,changed))continue;
                    if(mode==Mode::Apps&&!direct){
                        State::Discover(s);
                        s->cv.wait(lock,[&]{return changed()||!s->discovering;});
                        if(changed())continue;
                    }
                    auto q=s->query;
                    auto start=s->startApps,allApps=s->allApps;
                    lock.unlock();
                    auto current=[&]{std::lock_guard guard(s->mutex);return !changed();};
                    Result result{Status::Unavailable,{}};
                    auto early=[&](Result first){
#ifdef COVE_FIND_FIXTURE
                        if(s->fixture&&!s->fixture->staged)return;
#endif
                        std::lock_guard guard(s->mutex);
                        if(!changed())s->Publish(std::move(first));
                    };
                    auto files=[&](const std::wstring& query,bool literal,const auto& active){
                        if(immediateLocal&&delay){
                            std::unique_lock waitLock(s->mutex);
                            if(s->cv.wait_until(waitLock,deadline,changed))return Result{Status::Unavailable,{}};
                        }
                        if(!active())return Result{Status::Unavailable,{}};
#ifdef COVE_FIND_FIXTURE
                        if(s->fixture)return s->fixture->files(query,literal,active);
#endif
                        return IndexedOnly(query,literal,active);
                    };
                    try{result=Search(q,mode,current,start,allApps,early,files);}catch(...){
                        // Preserve usable partial rows if the provider fails unexpectedly.
                        std::lock_guard guard(s->mutex);
                        if(!changed()&&s->result->filesPending){
                            result=*s->result;result.filesPending=false;result.indexUnavailable=true;
                        }
                    }
                    lock.lock();
                    if(changed())continue;
                    s->startApps=std::move(start);
                    if(mode==Mode::Default&&!direct&&!allApps){
                        State::Discover(s);
                        result.appsPending=s->discovering||s->allApps!=nullptr;
                    }
                    s->Publish(std::move(result));
                }
                if(!s->result->appsPending)break;
                // First results have already been published. A new query
                // interrupts this wait without restarting the catalog.
                s->cv.wait(lock,[&]{return changed()||!s->discovering;});
                if(changed())continue;
                auto first=s->result;
                auto apps=s->allApps;
                auto q=s->query;
                lock.unlock();
                Result enriched;
                try{
                    if(apps)enriched=EnrichApps(*first,*apps,q);
                    else {enriched=*first;enriched.appsPending=false;}
                }catch(...){enriched=*first;enriched.appsPending=false;}
                lock.lock();
                if(changed())continue;
                s->Publish(std::move(enriched));
                break;
            }
            s->running=false;
        }).detach();
    }catch(...){s->running=false;s->result=std::make_shared<Result>(Result{Status::Unavailable,{}});}
}
bool Open(HWND hwnd,const Hit& hit){
    if(hit.target==Target::ShellApp||hit.target==Target::Setting)return OpenCatalogTarget(hwnd,hit);
    DWORD attrs{};
    if(!CheckLocal(hit.path,attrs))return false;
    if(hit.target==Target::Recent&&(!RecentTargetAllowed(hit.path)||(attrs&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT))))return false;
    return reinterpret_cast<INT_PTR>(ShellExecuteW(hwnd,L"open",hit.path.c_str(),nullptr,nullptr,SW_SHOWNORMAL))>32;
}
}
