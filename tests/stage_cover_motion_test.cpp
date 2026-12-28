#include "stage_cover_motion.h"
#include "cover_perspective.h"
#include <cassert>
#include <cstdio>
int main(){
    using M=cove::StageCoverMotion;
    for(float dt:{1.f/120,1.f/60,1.f/30,.5f}){
        M m;
        assert(m.Retarget(false)==M::Previous::None&&m.phase==1.f);
        assert(m.Retarget(false)==M::Previous::Current&&m.phase==0.f);
        float prior=0.f;
        for(int i=0;i<100&&m.phase<1.f;++i){
            m.Step(dt,false);
            assert(m.Blend()>=prior&&m.Blend()<=1.f);
            const auto p=cove::CoverFace(m.phase,240.f);
            assert(p.cosine>0.f&&p.cosine<=1.f&&p.fit>.8f&&p.fit<=1.f);
            if(m.phase>.01f&&m.phase<.99f)assert(std::fabs(p.slope)>0.f);
            prior=m.Blend();
        }
        assert(m.phase==1.f&&m.Blend()==1.f&&cove::CoverFace(m.phase,240.f).cosine==1.f);
        assert(m.Retarget(false)==M::Previous::Current);
        m.Step(dt,false);
        assert(m.phase<.5f&&m.Retarget(false)==M::Previous::Retain);
        for(int i=0;i<12;++i)m.Step(.03f,false);
        assert(m.phase>.5f&&m.phase<1.f&&m.Retarget(false)==M::Previous::Current);
        assert(!m.Step(dt,true)&&m.phase==1.f);
        assert(m.Retarget(true)==M::Previous::None&&m.phase==1.f);
    }
    const auto near=cove::CoverFace(.25f,240.f),far=cove::CoverFace(.75f,240.f);
    assert(near.slope>0.f&&far.slope<0.f&&near.cosine==far.cosine);
    assert(near.fit/(1.f-near.slope*120.f)>near.fit/(1.f+near.slope*120.f));
    for(float w:{48.f,128.f,240.f})for(float h:{48.f,100.f,240.f})for(int i=0;i<=100;++i){
        auto p=cove::CoverFace(i/100.f,w);
        auto contour=cove::CoverOutline(w,h,16.f,p);
        for(auto pt:contour){assert(std::fabs(pt.x)<=w*.5f+.001f);assert(std::fabs(pt.y)<=h*.5f+.001f);}
        assert(contour[0].x<contour[8].x&&contour[0].y<contour[8].y);
    }
    puts("Stage cover transitions: bounded timing, rapid skips, reduced motion and turn envelope passed");
}
