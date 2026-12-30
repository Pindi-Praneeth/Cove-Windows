#include "find_icon_source.h"
#include "indexed_find_catalog.h"
#include <shobjidl.h>
#include <wrl/client.h>
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cwchar>

using Microsoft::WRL::ComPtr;
using namespace cove::indexed;
namespace src=cove::find_art::source;
int wmain(int argc,wchar_t** argv){
    if(argc!=3)return 2;
    if(FAILED(CoInitializeEx(nullptr,COINIT_MULTITHREADED)))return 3;
    int rc=0;
    {
        ComPtr<IShellLinkW> link;ComPtr<IPersistFile> persist;
        if(FAILED(CoCreateInstance(CLSID_ShellLink,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&link)))||
           FAILED(link->SetPath(argv[1]))||FAILED(link->SetIconLocation(argv[1],0))||
           FAILED(link.As(&persist))||FAILED(persist->Save(argv[2],TRUE)))rc=4;
        else{
            for(int px:{32,48,64}){
                const auto pixels=src::LocalShortcut(argv[2],px);
                const bool ok=pixels&&pixels->size()==size_t(px*px)&&std::any_of(pixels->begin(),pixels->end(),[](auto p){return p>>24;});
                std::printf("synthetic local shortcut %dpx: %s\n",px,ok?"nonempty alpha icon":"fallback");
                if(!ok)rc=5;
            }
            if(src::LocalShortcut(L"\\\\\\\\unreachable.invalid\\\\share\\\\x.lnk"))rc=6;
        }
        const auto started=StartApps([]{return true;});
        const auto installed=ShellApps([]{return true;});
        for(auto name:{L"HC Player",L"WhatsApp",L"Settings"}){
            unsigned found=0,icons=0;
            auto probe=[&](const std::vector<Hit>& list){
                for(const auto& hit:list){
                    if(_wcsicmp(hit.name.c_str(),name))continue;
                    ++found;
                    for(int px:{32,48,64}){
                    const auto t0=std::chrono::steady_clock::now();
                    const auto result=src::Load(hit,px);
                    const auto elapsed=std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now()-t0).count();
                    if(result.pixels&&result.pixels->size()==size_t(px*px))++icons;
                    std::printf("%ls %dpx target=%d route=%d pixels=%zu time=%lldms\n",name,px,
                        static_cast<int>(hit.target),static_cast<int>(result.route),
                        result.pixels?result.pixels->size():size_t(0),static_cast<long long>(elapsed));
                    }
                }
            };
            probe(started);probe(installed);
            std::printf("%ls matching identities=%u icons=%u\n",name,found,icons);
        }
    }
    CoUninitialize();
    return rc;
}
