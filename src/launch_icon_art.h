#pragma once
#include "launch_icon_policy.h"
#include "gfx.h"
#include "safe_file.h"
#include <shobjidl.h>
#include <deque>

namespace cove::launch::art {
inline std::wstring ReadLocalIcon(const std::wstring& path,IWICImagingFactory* factory) {
    if(!factory||!LocalIconPath(path)||GetDriveTypeW(path.substr(0,3).c_str())!=DRIVE_FIXED)return {};
    safefile::Parents parents;
    if(!parents.Pin(path))return {};
    // Never follow reparse points, open alternate streams or hydrate offline content.
    auto file=safefile::Open(path,false,GENERIC_READ);
    BY_HANDLE_FILE_INFORMATION info{};LARGE_INTEGER size{};
    if(!file||!GetFileInformationByHandle(file.get(),&info)||
       (info.dwFileAttributes&(FILE_ATTRIBUTE_OFFLINE|FILE_ATTRIBUTE_RECALL_ON_OPEN|FILE_ATTRIBUTE_RECALL_ON_DATA_ACCESS))||
       !GetFileSizeEx(file.get(),&size)||size.QuadPart<=0||size.QuadPart>static_cast<LONGLONG>(kIconInputLimit))return {};
    std::vector<uint8_t> bytes(static_cast<size_t>(size.QuadPart));
    DWORD read=0;
    if(!ReadFile(file.get(),bytes.data(),static_cast<DWORD>(bytes.size()),&read,nullptr)||read!=bytes.size())return {};
    const auto fmt=InspectIconBytes(bytes);
    if(fmt==IconFormat::None)return {};
    // Instantiate Windows' PNG/ICO codecs explicitly, never arbitrary extension
    // handlers, shell thumbnails, third-party WIC codecs or embedded metadata.
    ComPtr<IWICStream> stream;ComPtr<IWICBitmapDecoder> decoder;
    const CLSID codec=fmt==IconFormat::Png?CLSID_WICPngDecoder:CLSID_WICIcoDecoder;
    if(FAILED(factory->CreateStream(&stream))||FAILED(stream->InitializeFromMemory(bytes.data(),static_cast<DWORD>(bytes.size())))||
       FAILED(CoCreateInstance(codec,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&decoder)))||
       FAILED(decoder->Initialize(stream.Get(),WICDecodeMetadataCacheOnDemand)))return {};
    UINT count=0;
    if(FAILED(decoder->GetFrameCount(&count))||!count||count>16)return {};
    ComPtr<IWICBitmapFrameDecode> best;UINT width=0,height=0;unsigned score=~0u;
    for(UINT i=0;i<count;++i){
        ComPtr<IWICBitmapFrameDecode> frame;UINT w=0,h=0;
        if(FAILED(decoder->GetFrame(i,&frame))||FAILED(frame->GetSize(&w,&h))||!w||!h||w>512||h>512)return {};
        const UINT edge=(std::max)(w,h);
        const unsigned rank=edge>=kIconSide?edge-kIconSide:512u+kIconSide-edge;
        if(rank<score){best=frame;width=w;height=h;score=rank;}
    }
    if(!best)return {};
    const UINT edge=(std::max)(width,height);
    const UINT w=(std::max)(1u,width*kIconSide/edge),h=(std::max)(1u,height*kIconSide/edge);
    ComPtr<IWICBitmapScaler> scaler;ComPtr<IWICFormatConverter> converter;
    if(FAILED(factory->CreateBitmapScaler(&scaler))||FAILED(scaler->Initialize(best.Get(),w,h,WICBitmapInterpolationModeFant))||
       FAILED(factory->CreateFormatConverter(&converter))||
       FAILED(converter->Initialize(scaler.Get(),GUID_WICPixelFormat32bppPBGRA,WICBitmapDitherTypeNone,nullptr,0,WICBitmapPaletteTypeCustom)))return {};
    IconPixels pixels{},packed{};
    if(FAILED(converter->CopyPixels(nullptr,w*4u,w*h*4u,packed.data())))return {};
    const size_t at=(static_cast<size_t>((kIconSide-h)/2u)*kIconSide+(kIconSide-w)/2u)*4u;
    for(UINT y=0;y<h;++y)
        std::copy_n(packed.data()+static_cast<size_t>(y)*w*4u,w*4u,pixels.data()+at+static_cast<size_t>(y)*kIconSide*4u);
    return EncodeIcon(pixels);
}
enum class PickStatus { Canceled, Invalid, Selected };
struct PickResult { PickStatus status=PickStatus::Canceled;std::wstring token; };
inline PickResult Choose(HWND owner,IWICImagingFactory* factory) {
    ComPtr<IFileOpenDialog> dialog;
    if(FAILED(CoCreateInstance(CLSID_FileOpenDialog,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&dialog))))return {PickStatus::Invalid,{}};
    DWORD flags=0;
    if(FAILED(dialog->GetOptions(&flags))||FAILED(dialog->SetOptions(flags|FOS_FORCEFILESYSTEM|FOS_FILEMUSTEXIST|FOS_PATHMUSTEXIST|
            FOS_DONTADDTORECENT|FOS_NOCHANGEDIR|FOS_NODEREFERENCELINKS)))return {PickStatus::Invalid,{}};
    COMDLG_FILTERSPEC spec{L"Local image or icon (PNG, ICO)",L"*.png;*.ico"};
    if(FAILED(dialog->SetFileTypes(1,&spec))||FAILED(dialog->SetTitle(L"Choose an icon image stored on this PC")))return {PickStatus::Invalid,{}};
    const HRESULT result=dialog->Show(owner);
    if(result==HRESULT_FROM_WIN32(ERROR_CANCELLED))return {};
    ComPtr<IShellItem> item;PWSTR name=nullptr;
    if(FAILED(result)||FAILED(dialog->GetResult(&item))||FAILED(item->GetDisplayName(SIGDN_FILESYSPATH,&name))||!name)
        return {PickStatus::Invalid,{}};
    std::wstring path(name);CoTaskMemFree(name);
    auto token=ReadLocalIcon(path,factory);
    if(token.empty())return {PickStatus::Invalid,{}};
    return {PickStatus::Selected,std::move(token)};
}
// A small target-scoped cache. It is only populated by already-visible tiles,
// contains normalized pixels rather than original files, and caches failures too.
struct CachedIcon {std::wstring token;ComPtr<ID2D1Bitmap> image;};
inline std::deque<CachedIcon>& Cache(){static std::deque<CachedIcon> cache;return cache;}
inline ID2D1RenderTarget*& Target(){static ID2D1RenderTarget* target=nullptr;return target;}
inline void Reset(){Cache().clear();Target()=nullptr;}
inline ID2D1Bitmap* Bitmap(Canvas& c,const std::wstring& token) {
    if(token.empty()||token.front()!=L'p')return nullptr;
    if(Target()!=c.Target()){Reset();Target()=c.Target();}
    auto& cache=Cache();
    for(auto& e:cache)if(e.token==token)return e.image.Get();
    if(cache.size()>=32)cache.pop_front();
    auto& e=cache.emplace_back();e.token=token;
    IconPixels pixels{};
    if(DecodeIcon(token,pixels)){
        const auto props=D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM,D2D1_ALPHA_MODE_PREMULTIPLIED),96.f,96.f);
        c.Target()->CreateBitmap({kIconSide,kIconSide},pixels.data(),kIconSide*4u,props,&e.image);
    }
    return e.image.Get();
}
}
