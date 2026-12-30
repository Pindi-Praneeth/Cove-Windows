#include "find_icons.h"
#include "find_icon_source.h"
#include "find_icon_size.h"
#include "find_file_icon_policy.h"
#include <algorithm>
#include <deque>
#include <mutex>
#include <thread>

namespace cove::find_art {
namespace {
using namespace indexed;
using Pixels=std::shared_ptr<const std::vector<uint32_t>>;
std::wstring Key(const Hit& hit){
    if(hit.target==Target::StartApp||hit.target==Target::ShellApp)return L"app:"+hit.path;
    if(hit.target!=Target::File&&hit.target!=Target::Recent)return {};
    const auto ext=file_type::Extension(hit.name,hit.directory);
    return ext.empty()?std::wstring{}:L"type:"+ext;
}
struct Request {std::wstring key;Hit app;};
struct Visit {
    std::mutex mutex;
    std::shared_ptr<const Result> shown;
    int first=0,end=0,px=32;
    std::deque<std::pair<std::wstring,Pixels>> cache; // At most 512 KiB pixels; includes negative entries. One bucket per visit.
    bool running=false;
    HWND notify=nullptr;UINT message=0;
    uint64_t generation=0; // invalidate in-flight pixels on visit reset
    auto Lookup(const std::wstring& key){
        return std::find_if(cache.begin(),cache.end(),[&](const auto& e){return e.first==key;});
    }
    bool Next(Request& request){
        if(shown)for(int i=first;i<end;++i){
            const auto& item=shown->hits[static_cast<size_t>(i)];
            const auto key=Key(item);
            if(!key.empty()&&Lookup(key)==cache.end()){
                request.key=key;
                // File requests carry only an extension; never copy the file path/name.
                request.app=key.starts_with(L"app:")?item:Hit{};
                return true;
            }
        }
        return false;
    }
};
std::shared_ptr<Visit> visit;
struct Art {std::weak_ptr<const std::vector<uint32_t>> source;ComPtr<ID2D1Bitmap> bitmap;};
std::deque<Art> images;
ID2D1RenderTarget* target=nullptr;
}
void Reset(){
    if(visit){std::lock_guard lock(visit->mutex);++visit->generation;visit->shown.reset();visit->cache.clear();visit->notify=nullptr;}
    images.clear();target=nullptr;
}
void Visible(const std::shared_ptr<const indexed::Result>& rows,int first,int end,HWND hwnd,UINT msg,float dpi){
    const int px=size::Bucket(dpi);
    if(rows){
        const int size=static_cast<int>(rows->hits.size());
        first=std::clamp(first,0,size);end=std::clamp(end,first,(std::min)(first+cove::find_art::size::kMaxEntries,size));
    }
    if(!rows||!hwnd||first>=end){
        if(visit){std::lock_guard lock(visit->mutex);visit->shown.reset();}
        return;
    }
    if(!visit)visit=std::make_shared<Visit>();
    auto work=visit;
    std::lock_guard guard(work->mutex);
    if(work->px!=px){
        ++work->generation;work->cache.clear();images.clear();work->px=px;
    }else if(work->shown==rows&&work->first==first&&work->end==end)return;
    work->shown=rows;work->first=first;work->end=end;work->notify=hwnd;work->message=msg;
    Request next;
    if(work->running||!work->Next(next))return;
    work->running=true;
    try{
        std::thread([work]{
            SetThreadPriority(GetCurrentThread(),THREAD_PRIORITY_BELOW_NORMAL);
            SetThreadErrorMode(SEM_FAILCRITICALERRORS,nullptr);
            const HRESULT hr=CoInitializeEx(nullptr,COINIT_MULTITHREADED);
            try{
                std::unique_lock lock(work->mutex);
                Request item;
                bool repaint=false;
                while(SUCCEEDED(hr)&&work->Next(item)){
                    const auto generation=work->generation;
                    const int pixelsAt=work->px;
                    lock.unlock();
                    Pixels pixels;
                    try{pixels=(item.key.starts_with(L"type:")?source::FileType(item.key.substr(5),pixelsAt):source::Load(item.app,pixelsAt)).pixels;}catch(...){}
                    lock.lock();
                    if(!work->shown)break;
                    if(generation!=work->generation)continue;
                    if(size::Full(work->cache.size()))work->cache.pop_front();
                    work->cache.emplace_back(item.key,pixels);
                    for(int i=work->first;pixels&&i<work->end;++i)
                        if(Key(work->shown->hits[static_cast<size_t>(i)])==item.key)repaint=true;
                }
                if(repaint&&work->shown&&work->notify)PostMessageW(work->notify,work->message,0,0);
                work->running=false;
            }catch(...){std::lock_guard lock(work->mutex);work->running=false;}
            if(SUCCEEDED(hr))CoUninitialize();
        }).detach();
    }catch(...){work->running=false;}
}
ID2D1Bitmap* Bitmap(Canvas& canvas,const indexed::Hit& hit){
    if(!visit)return nullptr;
    const auto key=Key(hit);if(key.empty())return nullptr;
    Pixels pixels;int px=32;
    {
        std::lock_guard guard(visit->mutex);
        auto it=visit->Lookup(key);
        if(it==visit->cache.end()||!it->second)return nullptr;
        pixels=it->second;px=visit->px;
    }
    if(target!=canvas.Target()){images.clear();target=canvas.Target();}
    std::erase_if(images,[](const Art& image){return image.source.expired();});
    for(auto& image:images)if(image.source.lock()==pixels)return image.bitmap.Get();
    if(size::Full(images.size()))images.pop_front();
    auto& image=images.emplace_back();
    image.source=pixels;
    const auto props=D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM,D2D1_ALPHA_MODE_PREMULTIPLIED));
    // Smaller cache-only fallback remains usable rather than being upsampled into a new buffer.
    const auto side=static_cast<UINT>(pixels->size()==size::Pixels(32)?32:px);
    if(pixels->size()!=size::Pixels(static_cast<int>(side))){images.pop_back();return nullptr;}
    if(FAILED(target->CreateBitmap({side,side},pixels->data(),side*4,props,&image.bitmap))){images.pop_back();return nullptr;}
    return image.bitmap.Get();
}
}
