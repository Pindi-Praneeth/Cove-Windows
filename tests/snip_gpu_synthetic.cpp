#include <windows.h>
#include <d3d11.h>
#include <wrl/client.h>
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <vector>
using Microsoft::WRL::ComPtr;
using Clock=std::chrono::steady_clock;
constexpr UINT W=2560,H=1600;
bool dev(ComPtr<ID3D11Device>& d,ComPtr<ID3D11DeviceContext>& c) {
 return SUCCEEDED(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,D3D11_CREATE_DEVICE_BGRA_SUPPORT,nullptr,0,D3D11_SDK_VERSION,&d,nullptr,&c));
}
bool texture(ID3D11Device* d,ComPtr<ID3D11Texture2D>& t,bool staging,const void* data=nullptr) {
 D3D11_TEXTURE2D_DESC desc{}; desc.Width=W;desc.Height=H;desc.MipLevels=1;desc.ArraySize=1;desc.Format=DXGI_FORMAT_B8G8R8A8_UNORM;desc.SampleDesc.Count=1;
 desc.Usage=staging?D3D11_USAGE_STAGING:D3D11_USAGE_DEFAULT;desc.CPUAccessFlags=staging?D3D11_CPU_ACCESS_READ:0;
 D3D11_SUBRESOURCE_DATA src{data,W*4,0};
 return SUCCEEDED(d->CreateTexture2D(&desc,data?&src:nullptr,&t));
}
bool read(ID3D11Device* d,ID3D11DeviceContext* c,ID3D11Texture2D* tex,std::vector<unsigned char>& pixels) {
 ComPtr<ID3D11Texture2D> stage; if(!texture(d,stage,true))return false;
 c->CopyResource(stage.Get(),tex);D3D11_MAPPED_SUBRESOURCE m{};
 if(FAILED(c->Map(stage.Get(),0,D3D11_MAP_READ,0,&m)))return false;
 for(UINT y=0;y<H;++y) std::memcpy(pixels.data()+size_t(y)*W*4,static_cast<unsigned char*>(m.pData)+size_t(y)*m.RowPitch,W*4);
 c->Unmap(stage.Get(),0); return true;
}
bool trial(bool fast,const std::vector<unsigned char>& expected,double& ms) {
 ComPtr<ID3D11Device> a,b;ComPtr<ID3D11DeviceContext> ac,bc;ComPtr<ID3D11Texture2D> frame,owned,dest;
 if(!dev(a,ac)||!texture(a.Get(),frame,false,expected.data()))return false;
 std::vector<unsigned char> cpu(expected.size()), actual(expected.size());
 auto start=Clock::now();
 if(!read(a.Get(),ac.Get(),frame.Get(),cpu)||cpu!=expected)return false;
 if(fast){
  if(!texture(a.Get(),owned,false))return false;
  ac->CopyResource(owned.Get(),frame.Get());b=a;bc=ac;
 } else if(!dev(b,bc))return false;
 if(!texture(b.Get(),dest,false))return false;
 const D3D11_BOX box{0,0,0,W,H,1};
 if(fast)bc->CopySubresourceRegion(dest.Get(),0,0,0,0,owned.Get(),0,&box);
 else bc->UpdateSubresource(dest.Get(),0,&box,cpu.data(),W*4,0);
 // Completion fence: wait for actual copy, not just CPU queue submission.
 D3D11_QUERY_DESC qd{D3D11_QUERY_EVENT,0};ComPtr<ID3D11Query> q; if(FAILED(b->CreateQuery(&qd,&q)))return false;bc->End(q.Get());bc->Flush();
 BOOL done=FALSE;for(;;){HRESULT hr=bc->GetData(q.Get(),&done,sizeof(done),D3D11_ASYNC_GETDATA_DONOTFLUSH);if(FAILED(hr))return false;if(hr==S_OK&&done)break;if(Clock::now()-start>std::chrono::seconds(5))return false;SwitchToThread();}
 ms=std::chrono::duration<double,std::milli>(Clock::now()-start).count();
 // Verify all pixels separately; no capture of real screen, no files.
 return read(b.Get(),bc.Get(),dest.Get(),actual)&&actual==expected;
}
int main(){
 std::vector<unsigned char> expected(size_t(W)*H*4);
 for(UINT y=0;y<H;++y)for(UINT x=0;x<W;++x){auto p=size_t(y*W+x)*4;expected[p]=static_cast<unsigned char>(x);expected[p+1]=static_cast<unsigned char>(y);expected[p+2]=static_cast<unsigned char>(x^y);expected[p+3]=255;}
 std::vector<double> old,now;double ms;
 for(int i=0;i<8;++i){for(int j=0;j<2;++j){bool fast=(i+j)%2!=0;if(!trial(fast,expected,ms)){std::puts("FAIL");return 1;}(fast?now:old).push_back(ms);std::printf("%s %.2f ms pixels OK\n",fast?"GPU":"CPU",ms);}}
 std::sort(old.begin(),old.end());std::sort(now.begin(),now.end());std::printf("median CPU %.2f GPU %.2f ms\n",(old[3]+old[4])/2,(now[3]+now[4])/2);
}
