#include <windows.h>
#include <d3d11.h>
#include <dxgi.h>
#include <dcomp.h>
#include <wrl/client.h>
#include <cstdio>
#include <vector>
#include <cstring>
using Microsoft::WRL::ComPtr;
int main(){
 constexpr UINT W=257,H=193;
 ComPtr<ID3D11Device> dev; ComPtr<ID3D11DeviceContext> ctx;
 ComPtr<IDXGIDevice> dxgi; ComPtr<IDCompositionDevice> dcomp;
 if(FAILED(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,D3D11_CREATE_DEVICE_BGRA_SUPPORT,nullptr,0,D3D11_SDK_VERSION,&dev,nullptr,&ctx))||
    FAILED(dev.As(&dxgi))||FAILED(DCompositionCreateDevice(dxgi.Get(),IID_PPV_ARGS(&dcomp))))return 1;
 std::vector<unsigned char> pixels(size_t(W)*H*4);
 for(UINT y=0;y<H;++y)for(UINT x=0;x<W;++x){
  auto p=(size_t(y)*W+x)*4;pixels[p]=static_cast<unsigned char>(x);pixels[p+1]=static_cast<unsigned char>(y);pixels[p+2]=static_cast<unsigned char>(x^y);pixels[p+3]=255;
 }
 D3D11_TEXTURE2D_DESC desc{};desc.Width=W;desc.Height=H;desc.Format=DXGI_FORMAT_B8G8R8A8_UNORM;desc.SampleDesc.Count=1;desc.MipLevels=1;desc.ArraySize=1;
 D3D11_SUBRESOURCE_DATA data{pixels.data(),W*4,0};ComPtr<ID3D11Texture2D> owned,stage;
 if(FAILED(dev->CreateTexture2D(&desc,&data,&owned)))return 2;
 desc.Usage=D3D11_USAGE_STAGING;desc.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
 if(FAILED(dev->CreateTexture2D(&desc,nullptr,&stage)))return 3;
 for(int i=0;i<2;++i){
  ComPtr<IDCompositionSurface> surface;ComPtr<ID3D11Texture2D> tex;POINT at{};
  if(FAILED(dcomp->CreateSurface(W,H,DXGI_FORMAT_B8G8R8A8_UNORM,DXGI_ALPHA_MODE_IGNORE,&surface)))return 4;
  if(FAILED(surface->BeginDraw(nullptr,IID_PPV_ARGS(&tex),&at)))return 5;
  D3D11_TEXTURE2D_DESC dst{};tex->GetDesc(&dst);
  if(dst.Format!=DXGI_FORMAT_B8G8R8A8_UNORM||dst.SampleDesc.Count!=1||at.x<0||at.y<0||
     UINT(at.x)+W>dst.Width||UINT(at.y)+H>dst.Height)return 6;
  const D3D11_BOX box{UINT(at.x),UINT(at.y),0,UINT(at.x)+W,UINT(at.y)+H,1};
  const D3D11_BOX src{0,0,0,W,H,1};
  if(i==0)ctx->UpdateSubresource(tex.Get(),0,&box,pixels.data(),W*4,0);
  else ctx->CopySubresourceRegion(tex.Get(),0,box.left,box.top,0,owned.Get(),0,&src);
  ctx->CopySubresourceRegion(stage.Get(),0,0,0,0,tex.Get(),0,&box);
  D3D11_MAPPED_SUBRESOURCE m{};if(FAILED(ctx->Map(stage.Get(),0,D3D11_MAP_READ,0,&m)))return 7;
  bool same=true;for(UINT y=0;y<H;++y)if(std::memcmp(pixels.data()+size_t(y)*W*4,static_cast<unsigned char*>(m.pData)+size_t(y)*m.RowPitch,W*4))same=false;
  ctx->Unmap(stage.Get(),0);
  if(FAILED(surface->EndDraw())||FAILED(dcomp->Commit())||!same)return 8;
  std::printf("%s frozen DirectComposition surface: all pixels equal; target %u x %u at %ld,%ld\n",i==0?"CPU":"GPU",dst.Width,dst.Height,at.x,at.y);
 }
 return 0;
}
