#include "indexed_find_catalog.h"
#include "indexed_find_policy.h"
#include <shlobj.h>
#include <shobjidl.h>
#include <shellapi.h>
#include <wrl/client.h>
#include <algorithm>
#include <memory>
#pragma comment(lib,"uuid.lib")

namespace cove::indexed {
namespace {
using Microsoft::WRL::ComPtr;
struct FreeTask {void operator()(void* p)const{CoTaskMemFree(p);}};
using TaskString=std::unique_ptr<wchar_t,FreeTask>;
struct Pidl {
    PIDLIST_ABSOLUTE ptr;
    explicit Pidl(PIDLIST_ABSOLUTE p):ptr(p){}
    ~Pidl(){if(ptr)ILFree(ptr);}
    PIDLIST_ABSOLUTE get()const{return ptr;}
    Pidl(const Pidl&)=delete;
    Pidl& operator=(const Pidl&)=delete;
};
constexpr size_t kMaxAppRows=512,kMaxVisited=768,kMaxRecentHits=8;
std::wstring Known(REFKNOWNFOLDERID id){
    PWSTR raw=nullptr;
    if(FAILED(SHGetKnownFolderPath(id,KF_FLAG_DONT_VERIFY,nullptr,&raw)))return {};
    TaskString ptr(raw);
    return raw?std::wstring(raw):std::wstring{};
}
bool LocalExisting(const std::wstring& p,DWORD* out=nullptr){
    if(!LocalPath(p))return false;
    const wchar_t root[]{p[0],L':',L'\\',0};
    const auto drive=GetDriveTypeW(root);
    if(drive!=DRIVE_FIXED&&drive!=DRIVE_REMOVABLE&&drive!=DRIVE_CDROM&&drive!=DRIVE_RAMDISK)return false;
    const auto attrs=GetFileAttributesW(p.c_str());
    if(attrs==INVALID_FILE_ATTRIBUTES)return false;
    if(out)*out=attrs;
    return true;
}
std::wstring Join(const std::wstring& root,const std::wstring& child){
    return root+(root.ends_with(L'\\')?L"":L"\\")+child;
}
bool Extension(const std::wstring& n,std::wstring_view suffix){
    const auto dot=n.find_last_of(L'.');
    return dot!=n.npos&&Fold(n.substr(dot))==suffix;
}
std::wstring BaseName(const std::wstring& path){
    const auto at=path.find_last_of(L'\\');
    return at==path.npos?path:path.substr(at+1);
}
struct FindHandle {
    HANDLE h=INVALID_HANDLE_VALUE;
    ~FindHandle(){if(h!=INVALID_HANDLE_VALUE)FindClose(h);}
};
void AddStart(std::vector<Hit>& out,const std::wstring& root,size_t depth,size_t& visited,const CurrentQuery& current){
    if(depth>4||!LocalPath(root)||!current()||visited>=kMaxVisited||out.size()>=kMaxAppRows)return;
    WIN32_FIND_DATAW data{};
    FindHandle entries{FindFirstFileW(Join(root,L"*").c_str(),&data)};
    if(entries.h==INVALID_HANDLE_VALUE)return;
    do{
        if(!current()||++visited>kMaxVisited||out.size()>=kMaxAppRows)break;
        std::wstring name=data.cFileName;
        if(name==L"."||name==L".."||(data.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT))continue;
        auto path=Join(root,name);
        if(data.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY){AddStart(out,path,depth+1,visited,current);continue;}
        if(!Extension(name,L".lnk")||!LocalPath(path))continue;
        name.resize(name.size()-4);
        out.push_back({std::move(path),std::move(name),false,true,Target::StartApp});
    }while(FindNextFileW(entries.h,&data));
}
std::wstring ItemName(IShellItem* item,SIGDN form){
    PWSTR raw=nullptr;
    if(!item||FAILED(item->GetDisplayName(form,&raw)))return {};
    TaskString ptr(raw);
    return raw?std::wstring(raw):std::wstring{};
}
std::vector<Hit> RecentAt(const std::wstring& folder,const std::wstring& query,const CurrentQuery& current){
    std::vector<Hit> result;
    DWORD folderAttrs{};
    if(!LocalExisting(folder,&folderAttrs)||!(folderAttrs&FILE_ATTRIBUTE_DIRECTORY)||(folderAttrs&FILE_ATTRIBUTE_REPARSE_POINT)||
        !Eligible(query)||LocalPath(query)||!current())return result;
    const NameQuery pattern(query);
    struct Link {std::wstring path;FILETIME modified;};
    std::vector<Link> links;
    WIN32_FIND_DATAW data{};
    FindHandle h{FindFirstFileW(Join(folder,L"*.lnk").c_str(),&data)};
    if(h.h==INVALID_HANDLE_VALUE)return result;
    size_t visited=0;
    do{
        if(++visited>kMaxVisited||!current())break;
        if(data.dwFileAttributes&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT))continue;
        std::wstring name=data.cFileName;
        if(!Extension(name,L".lnk"))continue;
        name.resize(name.size()-4);
        if(!pattern.MatchesFolded(Fold(name)))continue;
        auto path=Join(folder,data.cFileName);
        if(LocalPath(path))links.push_back({std::move(path),data.ftLastWriteTime});
    }while(FindNextFileW(h.h,&data));
    std::sort(links.begin(),links.end(),[](const Link& a,const Link& b){
        const auto order=CompareFileTime(&a.modified,&b.modified);
        return order?order>0:a.path<b.path;
    });
    size_t inspected=0;
    for(const auto& link:links){
        if(!current()||result.size()>=kMaxRecentHits||++inspected>24)break;
        ComPtr<IShellLinkW> sl;
        if(FAILED(CoCreateInstance(CLSID_ShellLink,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&sl))))continue;
        ComPtr<IPersistFile> persist;
        if(FAILED(sl.As(&persist))||FAILED(persist->Load(link.path.c_str(),STGM_READ)))continue;
        wchar_t target[32768]{};
        // Do not Resolve: no search, target opening, network traversal or prompts.
        if(FAILED(sl->GetPath(target,static_cast<int>(std::size(target)),nullptr,SLGP_RAWPATH)))continue;
        std::wstring path(target);
        DWORD attr{};
        if(!RecentTargetAllowed(path)||!LocalExisting(path,&attr)||(attr&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT)))continue;
        if(std::any_of(result.begin(),result.end(),[&](const Hit& item){return _wcsicmp(item.path.c_str(),path.c_str())==0;}))continue;
        auto name=BaseName(path);
        result.push_back({std::move(path),std::move(name),false,false,Target::Recent});
    }
    return result;
}
}

std::vector<Hit> StartApps(const CurrentQuery& current){
    std::vector<Hit> apps;
    size_t visited=0;
    for(auto id:{&FOLDERID_Programs,&FOLDERID_CommonPrograms}){
        if(!current())break;
        const auto root=Known(*id);
        DWORD attr{};
        if(LocalExisting(root,&attr)&&(attr&FILE_ATTRIBUTE_DIRECTORY)&&!(attr&FILE_ATTRIBUTE_REPARSE_POINT)){
            // Stable ties within each root, retaining user shortcuts before shared ones.
            const auto first=static_cast<std::ptrdiff_t>(apps.size());
            AddStart(apps,root,0,visited,current);
            std::sort(apps.begin()+first,apps.end(),[](const Hit& a,const Hit& b){return a.path<b.path;});
        }
    }
    return apps;
}
std::vector<Hit> ShellApps(const CurrentQuery& current){
    std::vector<Hit> apps;
    PIDLIST_ABSOLUTE raw=nullptr;
    if(FAILED(SHGetKnownFolderIDList(FOLDERID_AppsFolder,0,nullptr,&raw))||!raw)return apps;
    Pidl root(raw);
    ComPtr<IShellFolder> desktop,folder;
    if(FAILED(SHGetDesktopFolder(&desktop))||FAILED(desktop->BindToObject(root.get(),nullptr,IID_PPV_ARGS(&folder))))return apps;
    ComPtr<IEnumIDList> list;
    if(FAILED(folder->EnumObjects(nullptr,SHCONTF_FOLDERS|SHCONTF_NONFOLDERS,&list))||!list)return apps;
    size_t bytes=0;
    for(size_t i=0;i<kMaxAppRows&&current();++i){
        PITEMID_CHILD item=nullptr;ULONG got=0;
        if(list->Next(1,&item,&got)!=S_OK||!got||!item)break;
        Pidl child(item);
        ComPtr<IShellItem> shellItem;
        if(FAILED(SHCreateItemWithParent(root.get(),folder.Get(),child.get(),IID_PPV_ARGS(&shellItem))))continue;
        auto name=ItemName(shellItem.Get(),SIGDN_NORMALDISPLAY);
        auto path=CanonicalAppIdentity(ItemName(shellItem.Get(),SIGDN_DESKTOPABSOLUTEPARSING));
        if(name.empty()||name.size()>260||path.empty())continue;
        // The shell supplies an opaque child PIDL, not a command line. Keep
        // the absolute ID in memory so opening uses precisely this app item.
        auto full=ILCombine(root.get(),child.get());
        if(!full)continue;
        const auto size=ILGetSize(full);
        if(size==0||size>4096||bytes+size>512*1024){ILFree(full);continue;}
        bytes+=size;
        std::shared_ptr<void> native(reinterpret_cast<void*>(reinterpret_cast<ULONG_PTR>(full)),
            [](void* ptr){ILFree(static_cast<PIDLIST_ABSOLUTE>(ptr));});
        apps.push_back({std::move(path),std::move(name),false,true,Target::ShellApp,std::move(native)});
    }
    return apps;
}
std::vector<Hit> MatchApps(const std::vector<Hit>& catalog,const std::wstring& query,size_t limit){
    std::vector<Hit> result;
    if(!limit||!Eligible(query)||LocalPath(query))return result;
    const NameQuery pattern(query);
    struct Candidate {const Hit* hit;std::wstring folded;int rank;};
    std::vector<Candidate> matches;
    for(const auto& app:catalog){
        auto name=Fold(app.name);
        const int rank=pattern.RankFolded(name);
        if(rank<3)matches.push_back({&app,std::move(name),rank});
    }
    // Sort keys only. Copy paths and retain PIDLs just for the visible results.
    std::stable_sort(matches.begin(),matches.end(),[](const Candidate& a,const Candidate& b){
        if(a.rank!=b.rank)return a.rank<b.rank;
        if(a.folded!=b.folded)return a.folded<b.folded;
        if(a.hit->target!=b.hit->target)return a.hit->target<b.hit->target;
        return a.hit->target==Target::ShellApp&&a.hit->path<b.hit->path;
    });
    result.reserve((std::min)(matches.size(),limit));
    for(const auto& candidate:matches){
        if(result.size()>=limit)break;
        const auto& app=*candidate.hit;
        if(std::any_of(result.begin(),result.end(),[&](const Hit& old){return _wcsicmp(old.name.c_str(),app.name.c_str())==0;}))continue;
        result.push_back(app);
    }
    return result;
}
std::vector<Hit> WindowsSettings(const std::wstring& query){
    std::vector<Hit> hits;
    if(!Eligible(query)||LocalPath(query))return hits;
    const NameQuery pattern(query);
    for(const auto& s:SettingsLinks){
        std::wstring name=s.name;
        if(pattern.MatchesFolded(Fold(name+L" "+s.words))||pattern.RankFolded(Fold(name))<2)
            hits.push_back({s.uri,std::move(name),false,false,Target::Setting});
    }
    std::stable_sort(hits.begin(),hits.end(),[&](const Hit& a,const Hit& b){
        const auto first=Fold(a.name),second=Fold(b.name);
        const auto x=pattern.RankFolded(first),y=pattern.RankFolded(second);
        return x!=y?x<y:first<second;
    });
    if(hits.size()>6)hits.resize(6);
    return hits;
}
bool RecentTargetAllowed(const std::wstring& path){
    if(!LocalPath(path))return false;
    // Recent means a document/media result, not an executable or script.
    static constexpr std::wstring_view denied[]={L".exe",L".com",L".bat",L".cmd",L".ps1",L".vbs",L".js",L".jse",L".wsf",L".msi",L".msp",L".scr",L".dll",L".lnk",L".url",L".reg",L".pif",L".cpl",L".hta"};
    const auto name=std::wstring_view(path).substr(path.find_last_of(L'\\')+1);
    const auto dot=name.find_last_of(L'.');
    if(dot==name.npos)return true;
    const auto ext=Fold(name.substr(dot));
    return std::find(std::begin(denied),std::end(denied),std::wstring_view(ext))==std::end(denied);
}
std::vector<Hit> RecentFiles(const std::wstring& query,const CurrentQuery& current){
    // Called only by explicit Recent source mode, not ordinary search.
    return RecentAt(Known(FOLDERID_Recent),query,current);
}
std::vector<Hit> RecentMatchesAt(const std::wstring& folder,const std::wstring& query){
    return RecentAt(folder,query,[]{return true;});
}
bool AppTargetValid(const Hit& hit){
    if(hit.target!=Target::ShellApp||!AppFolderIdentity(hit.path)||!hit.nativeItem)return false;
    PIDLIST_ABSOLUTE raw=nullptr;
    if(FAILED(SHGetKnownFolderIDList(FOLDERID_AppsFolder,0,nullptr,&raw))||!raw)return false;
    Pidl root(raw);
    return ILIsParent(root.get(),static_cast<PCIDLIST_ABSOLUTE>(hit.nativeItem.get()),TRUE)!=FALSE;
}
bool OpenCatalogTarget(HWND hwnd,const Hit& hit){
    if(hit.target==Target::Setting){
        if(!ValidSettingUri(hit.path))return false;
        return reinterpret_cast<INT_PTR>(ShellExecuteW(hwnd,L"open",hit.path.c_str(),nullptr,nullptr,SW_SHOWNORMAL))>32;
    }
    if(hit.target==Target::ShellApp){
        if(!AppTargetValid(hit))return false;
        SHELLEXECUTEINFOW sei{sizeof(sei)};
        sei.fMask=SEE_MASK_IDLIST|SEE_MASK_FLAG_NO_UI;
        sei.hwnd=hwnd;sei.lpVerb=L"open";sei.lpIDList=hit.nativeItem.get();sei.nShow=SW_SHOWNORMAL;
        return ShellExecuteExW(&sei)!=FALSE;
    }
    return false;
}
}
