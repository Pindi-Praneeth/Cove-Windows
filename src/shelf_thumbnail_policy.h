// Shared, pure thumbnail-budget rules. No polling or platform calls.
#pragma once
#include <cstddef>
#include <cstdint>
namespace sys::shelfthumb {
inline constexpr unsigned IconPx=128, ImagePx=320, ExpandedPx=1024;
inline constexpr size_t DeviceBudget=16u*1024*1024, DeviceEntries=160, PendingLimit=24, PendingBig=2;
inline constexpr unsigned Requested(bool large,bool image){return large?ExpandedPx:image?ImagePx:IconPx;}
inline constexpr size_t Bytes(unsigned w,unsigned h){return w&&h&&w<=ExpandedPx&&h<=ExpandedPx?size_t(w)*h*4u:0;}
inline constexpr bool Within(unsigned w,unsigned h,unsigned limit){return w&&h&&w<=limit&&h<=limit;}
inline constexpr bool PendingAllowed(size_t all,size_t big,bool large){return all<PendingLimit&&(!large||big<PendingBig);}
inline constexpr size_t PendingPixelBudget=(PendingLimit-PendingBig)*size_t(ImagePx)*ImagePx*4+PendingBig*size_t(ExpandedPx)*ExpandedPx*4;
struct FitBox{float x,y,w,h;};
inline FitBox Contain(float width,float height,float imageW,float imageH){
    if(width<=0||height<=0||imageW<=0||imageH<=0)return {0,0,0,0};
    const float a=width/imageW,b=height/imageH,k=a<b?a:b,w=imageW*k,h=imageH*k;
    return {(width-w)*.5f,(height-h)*.5f,w,h};
}
// Evict before allocating the next bitmap. Each entry records a monotonically
// increasing per-access serial; both bytes and entry count are bounded.
template<class Map,class Evict>
void Reserve(Map& cache,size_t incoming,Evict evict){
    size_t used=0;for(const auto& e:cache)used+=e.second.bytes;
    while(!cache.empty()&&(cache.size()>=DeviceEntries||used>DeviceBudget||incoming>DeviceBudget-used)){
        auto oldest=cache.begin();for(auto it=cache.begin();it!=cache.end();++it)if(it->second.access<oldest->second.access)oldest=it;
        used-=oldest->second.bytes;evict(oldest->first);cache.erase(oldest);
    }
}
}
