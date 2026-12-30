#include "find_icon_source.h"
#include "find_icon_size.h"
#include "find_file_icon_policy.h"
#include "indexed_find_catalog.h"
#include "indexed_find_policy.h"
#include "safe_file.h"
#include <shobjidl.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <shellapi.h>
#include <wincodec.h>
#include <wrl/client.h>
#include <winrt/Windows.ApplicationModel.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Storage.h>
#include <winrt/Windows.Storage.Streams.h>
#include <algorithm>
#include <array>
#include <chrono>

namespace cove::find_art::source {
namespace {
using namespace indexed;
using Microsoft::WRL::ComPtr;
constexpr int kMaxPx=size::kMaxPx;
constexpr uint64_t kMaxIconBytes=512ull*1024*1024,kMaxLogoBytes=1024*1024,kMaxLinkBytes=1024*1024;
constexpr DWORD kUnsafeAttributes=FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_OFFLINE|
    FILE_ATTRIBUTE_RECALL_ON_DATA_ACCESS|FILE_ATTRIBUTE_RECALL_ON_OPEN;
bool FixedPath(const std::wstring& p){
    if(!LocalPath(p)||GetDriveTypeW(p.substr(0,3).c_str())!=DRIVE_FIXED)return false;
    const wchar_t drive[]{p[0],L':',0};wchar_t device[1024]{};
    if(!QueryDosDeviceW(drive,device,static_cast<DWORD>(std::size(device))))return false;
    const auto mapped=Fold(device);
    // Reject the redirectors and substituted aliases: only a physical local drive.
    return mapped.starts_with(L"\\device\\harddiskvolume");
}
safefile::Handle LocalFile(const std::wstring& path,uint64_t maximum,safefile::Parents& parents){
    if(!FixedPath(path)||!parents.Pin(path))return {};
    const auto attr=GetFileAttributesW(path.c_str());
    if(attr==INVALID_FILE_ATTRIBUTES||(attr&kUnsafeAttributes))return {};
    // Hold the file without write/delete sharing throughout resource extraction.
    auto file=safefile::Open(path,false,GENERIC_READ);
    BY_HANDLE_FILE_INFORMATION info{};
    if(!file||!GetFileInformationByHandle(file.get(),&info)||(info.dwFileAttributes&kUnsafeAttributes))return {};
    const uint64_t bytes=(uint64_t(info.nFileSizeHigh)<<32)|info.nFileSizeLow;
    return bytes&&bytes<=maximum?std::move(file):safefile::Handle{};
}
Pixels ValidPixels(std::array<uint32_t,kMaxPx*kMaxPx>& data,int kPx){
    const auto end=data.begin()+size::Pixels(kPx);
    if(std::none_of(data.begin(),end,[](auto p){return p>>24;}))return {};
    for(auto it=data.begin();it!=end;++it){
        auto& p=*it;
        const auto a=p>>24;
        p=(a<<24)|((std::min)((p>>16)&255u,a)<<16)|((std::min)((p>>8)&255u,a)<<8)|(std::min)(p&255u,a);
    }
    return std::make_shared<const std::vector<uint32_t>>(data.begin(),end);
}
Pixels Rasterize(HICON icon,int kPx){
    if(!icon)return {};
    BITMAPINFO bi{};bi.bmiHeader={sizeof(BITMAPINFOHEADER),kPx,-kPx,1,32,BI_RGB};
    HDC dc=CreateCompatibleDC(nullptr);void* bits=nullptr;
    HBITMAP dib=dc?CreateDIBSection(dc,&bi,DIB_RGB_COLORS,&bits,nullptr,0):nullptr;
    std::array<uint32_t,kMaxPx*kMaxPx> data{};bool ready=false;
    if(dib&&bits){
        auto old=SelectObject(dc,dib);
        if(old&&old!=HGDI_ERROR){
            std::fill_n(static_cast<uint32_t*>(bits),size::Pixels(kPx),0u);
            if(DrawIconEx(dc,0,0,icon,kPx,kPx,0,nullptr,DI_NORMAL)){
                GdiFlush();std::copy_n(static_cast<uint32_t*>(bits),size::Pixels(kPx),data.begin());ready=true;
            }
            SelectObject(dc,old);
        }
    }
    if(dib)DeleteObject(dib);if(dc)DeleteDC(dc);
    return ready?ValidPixels(data,kPx):Pixels{};
}
Pixels ResourceIcon(const std::wstring& path,int at,int kPx){
    const auto folded=Fold(path);
    if(!folded.ends_with(L".exe")&&!folded.ends_with(L".dll")&&!folded.ends_with(L".ico"))return {};
    safefile::Parents parents;
    auto pinned=LocalFile(path,folded.ends_with(L".ico")?kMaxLogoBytes:kMaxIconBytes,parents);
    if(!pinned)return {};
    HICON icon=nullptr;
    // Windows chooses the best available embedded resource at the requested pixel size.
    const auto status=SHDefExtractIconW(path.c_str(),at,0,&icon,nullptr,static_cast<UINT>(kPx));
    Pixels result;
    if(status==S_OK&&icon)result=Rasterize(icon,kPx);
    if(icon)DestroyIcon(icon);
    return result;
}
bool StartPath(const std::wstring& p){
    const auto fold=Fold(p);
    for(auto id:{&FOLDERID_Programs,&FOLDERID_CommonPrograms}){
        PWSTR raw=nullptr;
        if(FAILED(SHGetKnownFolderPath(*id,KF_FLAG_DONT_VERIFY,nullptr,&raw))||!raw)continue;
        std::wstring root(raw);CoTaskMemFree(raw);
        if(root.empty()||!FixedPath(root))continue;
        if(!root.ends_with(L'\\'))root+=L'\\';
        if(fold.starts_with(Fold(root)))return true;
    }
    return false;
}
std::wstring PackageFamily(std::wstring_view aumid){
    const auto sep=aumid.find(L'!');
    if(sep==aumid.npos||sep==0||sep+1>=aumid.size()||aumid.find(L'!',sep+1)!=aumid.npos)return {};
    const auto family=aumid.substr(0,sep);
    const auto underscore=family.find_last_of(L'_');
    if(underscore==family.npos||underscore==0||family.size()-underscore-1!=13)return {};
    for(auto c:family.substr(underscore+1))
        if(!((c>=L'0'&&c<=L'9')||(c>=L'a'&&c<=L'z')||(c>=L'A'&&c<=L'Z')))return {};
    return std::wstring(family);
}
Pixels DecodeLogo(const std::vector<uint8_t>& bytes,int kPx){
    if(bytes.size()<8||bytes.size()>kMaxLogoBytes)return {};
    // Instantiate only Microsoft's built-in PNG/JPEG decoder and never a
    // file association, thumbnail or arbitrary registered codec handler.
    constexpr uint8_t png[]={137,80,78,71,13,10,26,10};
    const bool isPng=std::equal(std::begin(png),std::end(png),bytes.begin());
    const bool isJpg=bytes[0]==0xff&&bytes[1]==0xd8;
    if(!isPng&&!isJpg)return {};
    ComPtr<IWICImagingFactory> f;ComPtr<IWICBitmapDecoder> dec;ComPtr<IStream> stream;
    stream.Attach(SHCreateMemStream(bytes.data(),static_cast<UINT>(bytes.size())));
    if(!stream||FAILED(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&f)))||
       FAILED(CoCreateInstance(isPng?CLSID_WICPngDecoder:CLSID_WICJpegDecoder,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&dec)))||
       FAILED(dec->Initialize(stream.Get(),WICDecodeMetadataCacheOnDemand)))return {};
    ComPtr<IWICBitmapFrameDecode> frame;UINT width=0,height=0;
    if(FAILED(dec->GetFrame(0,&frame))||FAILED(frame->GetSize(&width,&height))||!width||!height||width>1024||height>1024)return {};
    const UINT maxSide=(std::max)(width,height);
    const UINT px=static_cast<UINT>(kPx);
    const UINT w=(std::max)(1u,(width*px+maxSide/2)/maxSide);
    const UINT h=(std::max)(1u,(height*px+maxSide/2)/maxSide);
    ComPtr<IWICBitmapScaler> scaler;ComPtr<IWICFormatConverter> conv;
    // Premultiply before filtering to prevent color halos at translucent edges.
    if(FAILED(f->CreateFormatConverter(&conv))||FAILED(conv->Initialize(frame.Get(),GUID_WICPixelFormat32bppPBGRA,
       WICBitmapDitherTypeNone,nullptr,0,WICBitmapPaletteTypeCustom))||
       FAILED(f->CreateBitmapScaler(&scaler))||FAILED(scaler->Initialize(conv.Get(),w,h,WICBitmapInterpolationModeFant)))return {};
    std::array<uint32_t,kMaxPx*kMaxPx> scaled{},out{};
    if(FAILED(scaler->CopyPixels(nullptr,w*4,w*h*4,reinterpret_cast<BYTE*>(scaled.data()))))return {};
    for(UINT y=0;y<h;++y)std::copy_n(scaled.begin()+y*w,w,out.begin()+((px-h)/2+y)*px+(px-w)/2);
    return ValidPixels(out,kPx);
}
Pixels PackageLogo(const std::wstring& canonical,int kPx){
    const auto id=canonical.substr(kAppsFolderIdentity.size());
    const auto family=PackageFamily(id);
    if(family.empty())return {};
    using namespace winrt::Windows::ApplicationModel;
    using namespace winrt::Windows::Foundation;
    using namespace winrt::Windows::Storage::Streams;
    try{
        const auto app=AppInfo::GetFromAppUserModelId(id);
        if(!app||_wcsicmp(app.AppUserModelId().c_str(),id.c_str())||
           _wcsicmp(app.PackageFamilyName().c_str(),family.c_str()))return {};
        const auto package=app.Package();
        if(!package||!package.Status().VerifyIsOK())return {};
        const std::wstring root(package.InstalledLocation().Path().c_str());
        // App manifest tiles are package-relative resources. Accept only an
        // installed, non-reparse, local physical package root; no URI resolve.
        if(!FixedPath(root))return {};
        // Package resource resolution is performed by Windows for this
        // registered package identity, not by opening any path ourselves.
        // Inspect *every* ancestor's metadata for reparse/offline flags.
        // WindowsApps prevents ordinary file handles; no ACL change, direct
        // package file read, or unvalidated path fallback is needed.
        for(size_t pos=3;;){
            const auto end=root.find(L'\\',pos);
            const auto part=root.substr(0,end);
            const auto attr=GetFileAttributesW(part.c_str());
            if(attr==INVALID_FILE_ATTRIBUTES||!(attr&FILE_ATTRIBUTE_DIRECTORY)||
               (attr&(kUnsafeAttributes&~DWORD(FILE_ATTRIBUTE_DIRECTORY))))return {};
            if(end==root.npos)break;
            pos=end+1;
        }
        auto open=app.DisplayInfo().GetLogo({float(kPx*2),float(kPx*2)}).OpenReadAsync();
        if(open.wait_for(std::chrono::seconds(2))!=AsyncStatus::Completed){open.Cancel();return {};}
        auto stream=open.GetResults();
        if(!stream||!stream.Size()||stream.Size()>kMaxLogoBytes)return {};
        const auto count=static_cast<uint32_t>(stream.Size());
        DataReader reader(stream.GetInputStreamAt(0));
        auto read=reader.LoadAsync(count);
        if(read.wait_for(std::chrono::seconds(2))!=AsyncStatus::Completed){read.Cancel();return {};}
        if(read.GetResults()!=count)return {};
        std::vector<uint8_t> bytes(count);
        reader.ReadBytes(bytes);
        return DecodeLogo(bytes,kPx);
    }catch(...){return {};}
}
Pixels CacheIcon(IShellItem* item,int kPx){
    ComPtr<IShellItemImageFactory> factory;
    if(FAILED(item->QueryInterface(IID_PPV_ARGS(&factory))))return {};
    HBITMAP bmp=nullptr;
    if(FAILED(factory->GetImage({kPx,kPx},static_cast<SIIGBF>(SIIGBF_ICONONLY|SIIGBF_INCACHEONLY),&bmp))||!bmp)return {};
    BITMAPINFO bi{};bi.bmiHeader={sizeof(BITMAPINFOHEADER),kPx,-kPx,1,32,BI_RGB};
    BITMAP bm{};std::array<uint32_t,kMaxPx*kMaxPx> data{};
    auto dc=CreateCompatibleDC(nullptr);
    const bool ok=dc&&GetObjectW(bmp,sizeof(bm),&bm)&&bm.bmWidth==kPx&&bm.bmHeight==kPx&&
        GetDIBits(dc,bmp,0,static_cast<UINT>(kPx),data.data(),&bi,DIB_RGB_COLORS)==kPx;
    if(dc)DeleteDC(dc);
    DeleteObject(bmp);
    return ok?ValidPixels(data,kPx):Pixels{};
}
}
Pixels LocalExecutable(const std::wstring& path,int px){
    if(!Fold(path).ends_with(L".exe"))return {};
    return ResourceIcon(path,0,size::Normalize(px));
}
Pixels LocalPackageApp(const std::wstring& aumid,int px){
    if(!indexed::RelativeAppId(aumid)||PackageFamily(aumid).empty())return {};
    return PackageLogo(indexed::CanonicalAppIdentity(aumid),size::Normalize(px));
}
Loaded FileType(const std::wstring& extension,int px){
    if(extension.empty()||file_type::Extension(L"x"+extension)!=extension)return {};
    // Read only the extension association DefaultIcon string; do not ask a
    // shell file/thumbnail handler or pass an actual search result path.
    auto query=[&](ASSOCF flags)->Pixels{
        wchar_t raw[4096]{};DWORD chars=static_cast<DWORD>(std::size(raw));
        if(AssocQueryStringW(flags,ASSOCSTR_DEFAULTICON,extension.c_str(),nullptr,raw,&chars)!=S_OK||
           chars==0||chars>std::size(raw)||raw[chars-1]!=0)return {};
        auto spec=file_type::Parse(std::wstring_view(raw,chars-1));
        if(spec.path.empty())return {};
        if(spec.path.front()==L'%'){
            wchar_t expanded[4096]{};
            const auto n=ExpandEnvironmentStringsW(spec.path.c_str(),expanded,static_cast<DWORD>(std::size(expanded)));
            if(!n||n>std::size(expanded))return {};
            spec.path=expanded;
        }
        if(spec.path.find(L'%')!=spec.path.npos)return {};
        return ResourceIcon(spec.path,spec.index,size::Normalize(px));
    };
    // Media must look like files, not their default opener (e.g. Edge for SVG).
    // Use the documented Windows category icon first for those formats.
    using namespace find_visual;
    auto stock=[&](SHSTOCKICONID category)->Pixels{
        if(category==SIID_INVALID)return {};
        SHSTOCKICONINFO info{};info.cbSize=sizeof(info);
        if(SUCCEEDED(SHGetStockIconInfo(category,SHGSI_ICONLOCATION,&info)))
            return ResourceIcon(info.szPath,info.iIcon,size::Normalize(px));
        return {};
    };
    SHSTOCKICONID category=SIID_INVALID;
    const bool media=OneOf(extension,images)||OneOf(extension,audio)||OneOf(extension,videos);
    if(OneOf(extension,images))category=SIID_IMAGEFILES;
    else if(OneOf(extension,audio))category=SIID_AUDIOFILES;
    else if(OneOf(extension,videos))category=SIID_VIDEOFILES;
    else if(OneOf(extension,archives))category=SIID_ZIPFILE;
    else if(OneOf(extension,documents)||Equal(extension,L".pdf"))category=SIID_DOCNOASSOC;
    if(media){
        if(auto pixels=stock(category))return {pixels,Route::StockFileType};
        return {}; // keep Cove's category glyph, never a misleading app logo
    }
    constexpr auto flags=static_cast<ASSOCF>(ASSOCF_INIT_IGNOREUNKNOWN|ASSOCF_NOTRUNCATE|ASSOCF_NOFIXUPS);
    if(auto pixels=query(flags))return {pixels,Route::FileType};
    if(auto pixels=query(static_cast<ASSOCF>(flags|ASSOCF_PER_MACHINE_ONLY)))return {pixels,Route::FileType};
    if(auto pixels=stock(category))return {pixels,Route::StockFileType};
    return {};
}
Pixels LocalShortcut(const std::wstring& path,int px){
    const int kPx=size::Normalize(px);
    if(!Fold(path).ends_with(L".lnk"))return {};
    safefile::Parents parents;
    auto pinned=LocalFile(path,kMaxLinkBytes,parents);
    if(!pinned)return {};
    ComPtr<IShellLinkW> link;ComPtr<IPersistFile> persist;
    if(FAILED(CoCreateInstance(CLSID_ShellLink,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&link)))||
       FAILED(link.As(&persist))||FAILED(persist->Load(path.c_str(),STGM_READ)))return {};
    wchar_t file[32768]{};int index=0;
    // Use only the explicit local icon resource or the raw local executable.
    // Never Resolve, expand environment paths, inspect arguments, or invoke.
    if(link->GetIconLocation(file,static_cast<int>(std::size(file)),&index)==S_OK&&file[0])
        if(auto pixels=ResourceIcon(file,index,kPx))return pixels;
    if(link->GetPath(file,static_cast<int>(std::size(file)),nullptr,SLGP_RAWPATH)!=S_OK)return {};
    return ResourceIcon(file,0,kPx);
}
Loaded Load(const indexed::Hit& hit,int px){
    const int kPx=size::Normalize(px);
    if(hit.target==Target::StartApp){
        if(!StartPath(hit.path))return {};
        if(auto pixels=LocalShortcut(hit.path,kPx))return {pixels,Route::ShortcutResource};
        return {};
    }
    if(hit.target!=Target::ShellApp||!AppTargetValid(hit))return {};
    ComPtr<IShellItem> item;
    if(FAILED(SHCreateItemFromIDList(static_cast<PCIDLIST_ABSOLUTE>(hit.nativeItem.get()),IID_PPV_ARGS(&item))))return {};
    PWSTR raw=nullptr;
    if(FAILED(item->GetDisplayName(SIGDN_DESKTOPABSOLUTEPARSING,&raw))||!raw)return {};
    auto identity=CanonicalAppIdentity(raw);CoTaskMemFree(raw);
    if(identity.empty()||_wcsicmp(identity.c_str(),hit.path.c_str()))return {};
    // Package metadata (when applicable) first: cache-only can give a
    // generic class icon. Never extract from arbitrary shell namespaces.
    if(auto pixels=PackageLogo(identity,kPx))return {pixels,Route::PackageLogo};
    if(auto pixels=CacheIcon(item.Get(),kPx))return {pixels,Route::ShellCache};
    // A cache miss at a larger size must not discard a usable previously cached medium icon.
    if(kPx>32)if(auto pixels=CacheIcon(item.Get(),32))return {pixels,Route::ShellCache};
    return {};
}
}
