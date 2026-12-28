#pragma once
#include <algorithm>
#include <array>
#include <cmath>
namespace cove {
struct CoverProjection {
    float cosine=1.f, slope=0.f;
    // A genuine projective transform: the near and far edges have unequal
    // heights. The projected image stays inside the original hit rectangle.
    float fit=1.f;
};
inline CoverProjection CoverFace(float phase,float width) {
    phase=std::clamp(phase,0.f,1.f);
    const float t=phase<.5f?phase*2.f:(1.f-phase)*2.f;
    const float angle=(phase<.5f?1.f:-1.f)*1.52f*t*t*(3.f-2.f*t);
    const float k=std::sin(angle)*.30f/(std::max)(width,1.f);
    return {std::cos(angle),k,1.f-std::fabs(k)*width*.5f};
}
struct CoverPoint {float x,y;};
// Match the bitmap perspective for a rounded, antialiased outer silhouette.
// A small fixed contour is sufficient: no intermediate image allocation.
inline std::array<CoverPoint,36> CoverOutline(float w,float h,float radius,const CoverProjection& p) {
    std::array<CoverPoint,36> result{};
    const float hw=w*.5f,hh=h*.5f;
    const float r=std::clamp(radius,0.f,(std::min)(hw,hh));
    constexpr float pi=3.14159265358979323846f;
    const float xs[]{hw-r,hw-r,-hw+r,-hw+r};
    const float ys[]{-hh+r,hh-r,hh-r,-hh+r};
    for(int corner=0;corner<4;++corner){
        for(int step=0;step<=8;++step){
            const float a=(-1.f+corner+step/8.f)*pi*.5f;
            const float x=xs[corner]+r*std::cos(a),y=ys[corner]+r*std::sin(a);
            const float d=1.f+p.slope*x;
            result[corner*9+step]={p.fit*p.cosine*x/d,p.fit*y/d};
        }
    }
    return result;
}
}
