#include "../src/launch_icon_art.h"
#include <cassert>
#include <iostream>
using namespace cove::launch;
int wmain(){
    assert(SUCCEEDED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED)));
    ComPtr<IWICImagingFactory> factory;
    assert(SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&factory))));
    wchar_t temp[MAX_PATH]{};
    const DWORD n=GetTempPathW(MAX_PATH,temp);assert(n&&n<MAX_PATH);
    GUID id{};wchar_t unique[44]{};
    assert(SUCCEEDED(CoCreateGuid(&id))&&StringFromGUID2(id,unique,44));
    const std::wstring root=std::wstring(temp)+L"CoveIconTest-"+unique;
    assert(CreateDirectoryW(root.c_str(),nullptr));
    const auto path=root+L"\\fixture.png",iconPath=root+L"\\fixture.ico";
    // Synthetic 8x16 opaque red image; WIC writes a private test fixture.
    {
        ComPtr<IWICStream> stream;ComPtr<IWICBitmapEncoder> encoder;ComPtr<IWICBitmapFrameEncode> frame;
        assert(SUCCEEDED(factory->CreateStream(&stream)));
        assert(SUCCEEDED(stream->InitializeFromFilename(path.c_str(),GENERIC_WRITE)));
        assert(SUCCEEDED(factory->CreateEncoder(GUID_ContainerFormatPng,nullptr,&encoder)));
        assert(SUCCEEDED(encoder->Initialize(stream.Get(),WICBitmapEncoderNoCache)));
        assert(SUCCEEDED(encoder->CreateNewFrame(&frame,nullptr))&&SUCCEEDED(frame->Initialize(nullptr))&&SUCCEEDED(frame->SetSize(8,16)));
        WICPixelFormatGUID format=GUID_WICPixelFormat32bppBGRA;
        assert(SUCCEEDED(frame->SetPixelFormat(&format))&&format==GUID_WICPixelFormat32bppBGRA);
        std::vector<uint8_t> raw(8*16*4);
        for(size_t i=0;i<raw.size();i+=4){raw[i+2]=255;raw[i+3]=255;}
        assert(SUCCEEDED(frame->WritePixels(16,32,static_cast<UINT>(raw.size()),raw.data())));
        assert(SUCCEEDED(frame->Commit())&&SUCCEEDED(encoder->Commit()));
    }
    IconPixels pixels{};
    const auto png=art::ReadLocalIcon(path,factory.Get());assert(DecodeIcon(png,pixels));
    assert(pixels[3]==0&&pixels[(16*32+16)*4+2]==255&&pixels[(16*32+16)*4+3]==255);
    // Reuse the synthetic PNG bytes as a standards-compliant ICO entry, not an external asset.
    auto f=safefile::Open(path,false,GENERIC_READ);LARGE_INTEGER size{};
    assert(f&&GetFileSizeEx(f.get(),&size)&&size.QuadPart>0&&size.QuadPart<65536);
    std::vector<uint8_t> ico(22+static_cast<size_t>(size.QuadPart));
    ico[2]=1;ico[4]=1;ico[6]=8;ico[7]=16;ico[10]=1;ico[12]=32;ico[18]=22;
    const auto sz=static_cast<DWORD>(size.QuadPart);
    ico[14]=static_cast<uint8_t>(sz);ico[15]=static_cast<uint8_t>(sz>>8);
    DWORD got=0;assert(ReadFile(f.get(),ico.data()+22,sz,&got,nullptr)&&got==sz);f.reset();
    {
        auto out=safefile::Own(CreateFileW(iconPath.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr));
        DWORD written=0;assert(out&&WriteFile(out.get(),ico.data(),static_cast<DWORD>(ico.size()),&written,nullptr)&&written==ico.size());
    }
    const auto token=art::ReadLocalIcon(iconPath,factory.Get());assert(DecodeIcon(token,pixels));
    assert(art::ReadLocalIcon(root+L"\\missing.png",factory.Get()).empty());
    assert(art::ReadLocalIcon(L"\\\\example.invalid\\share\\x.png",factory.Get()).empty());
    assert(DeleteFileW(path.c_str())&&DeleteFileW(iconPath.c_str())&&RemoveDirectoryW(root.c_str()));
    factory.Reset();CoUninitialize();
    std::cout<<"Actual Windows PNG and ICO WIC import, aspect ratio, alpha, rejection and cleanup passed\n";
}
