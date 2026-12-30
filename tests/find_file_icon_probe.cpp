#include "find_icon_source.h"
#include "shelf_provenance.h"
#include <windows.h>
#include <objbase.h>
#include <algorithm>
#include <chrono>
#include <cstdio>
namespace src=cove::find_art::source;
int wmain(){
 if(FAILED(CoInitializeEx(nullptr,COINIT_MULTITHREADED)))return 2;
 int rc=0;
 for(auto ext:{L".pdf",L".docx",L".xlsx",L".pptx",L".png",L".svg",L".java",L".zip",L".mp3",L".mp4"}){
    for(int px:{32,64}){
        const auto start=std::chrono::steady_clock::now();
        const auto icon=src::FileType(ext,px);
        const auto elapsed=std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now()-start).count();
        const bool valid=icon.pixels&&icon.pixels->size()==size_t(px*px)&&
            std::any_of(icon.pixels->begin(),icon.pixels->end(),[](auto p){return p>>24;});
        std::printf("%ls %dpx route=%d pixels=%zu %s %lldms\n",ext,px,int(icon.route),icon.pixels?icon.pixels->size():0,valid?"nonempty":"fallback",static_cast<long long>(elapsed));
        if(icon.pixels&&!valid)rc=3;
        if((std::wstring_view(ext)==L".png"||std::wstring_view(ext)==L".mp3"||std::wstring_view(ext)==L".svg"||std::wstring_view(ext)==L".mp4")&&(!valid||icon.route!=src::Route::StockFileType))rc=6;
    }
 }
 if(src::FileType(L"C:\\forbidden.pdf").pixels||src::FileType(L".exe").pixels||src::FileType(L".unknown").pixels)rc=4;
 wchar_t win[MAX_PATH]{};
 const auto n=GetWindowsDirectoryW(win,MAX_PATH);
 if(n&&n<MAX_PATH){
    std::wstring path(win);path+=L"\\explorer.exe";
    const auto owner=src::LocalExecutable(path);
    std::printf("Windows Explorer resource: %s\n",owner&&owner->size()==1024?"nonempty":"fallback");
 }
 // Validate only these known generic app identities from documented App Paths or
 // standard install roots. Never inspect running processes or clipboard history.
 for(auto key:{L"winword",L"excel",L"code",L"rustyfiles"}){
    namespace meta=sys::shelfmeta;
    bool found=false,icon=false;
    auto probe=[&](std::wstring path){
        if(!meta::InstalledOwnerIconPath(key,path))return;
        const auto art=src::LocalExecutable(path);
        if(art&&art->size()==1024)found=icon=true;
    };
    const std::wstring registry=std::wstring(L"Software\\Microsoft\\Windows\\CurrentVersion\\App Paths\\")+meta::InstalledOwnerIconExe(key);
    for(auto hive:{HKEY_CURRENT_USER,HKEY_LOCAL_MACHINE}){
        wchar_t path[4096]{};DWORD bytes=sizeof(path);
        if(RegGetValueW(hive,registry.c_str(),nullptr,RRF_RT_REG_SZ|RRF_RT_REG_EXPAND_SZ,nullptr,path,&bytes)==ERROR_SUCCESS)
            probe(path);
    }
    for(auto root:{L"ProgramFiles",L"ProgramFiles(x86)",L"LOCALAPPDATA"}){
        wchar_t path[4096]{};
        const auto length=GetEnvironmentVariableW(root,path,4096);
        if(!length||length>=4096)continue;
        probe(std::wstring(path)+meta::InstalledOwnerIconSuffix(key));
        if(_wcsicmp(root,L"LOCALAPPDATA")==0)probe(std::wstring(path)+L"\\Programs"+meta::InstalledOwnerIconSuffix(key));
    }
    std::printf("Shelf %ls canonical file=%s art=%s\n",key,found?"found":"unavailable",icon?"nonempty":"fallback");
 }
 if(src::LocalExecutable(L"\\\\invalid-server\\share\\explorer.exe"))rc=5;
 const auto snip=src::LocalPackageApp(L"Microsoft.ScreenSketch_8wekyb3d8bbwe!App",32);
 std::printf("Snipping Tool registered package logo: %s\n",snip&&snip->size()==1024?"nonempty":"fallback");
 if(src::LocalPackageApp(L"unverified://host/icon")||src::LocalPackageApp(L"invalid!app"))rc=7;
 if(!snip||snip->size()!=1024)rc=8;
 CoUninitialize();return rc;
}
