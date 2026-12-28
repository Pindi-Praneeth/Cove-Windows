#include "../src/anim.h"
#include <cstdio>
#include <cassert>
int main(){
    const float schedule[]={1.f/60,1.f/144,.045f,.016f,.2f,1.f/30,.008f};
    float worstDrawer=0,worstPin=0;
    for(float speed:{.6f,1.f,1.6f})for(float stiff:{.6f,1.f,1.4f}){
        anim::Spring d;d.value=38;d.target=372;d.stiff=900*stiff;d.damp=1;
        auto step=[&](int i){float was=d.value;
            auto moving=anim::StepDrawer(d,schedule[i%7],speed,420);
            float delta=std::fabs(d.value-was);worstDrawer=std::max(worstDrawer,delta);
            assert(delta<=anim::kDrawerPresentStep+.001f);assert(d.value>=0&&d.value<=420);return moving;
        };
        for(int cycle=0;cycle<25;++cycle){
            for(int j=0;j<4+cycle%8;++j)step(j);
            float at=d.value,velocity=d.vel;d.target=cycle%2?372.f:0.f;
            assert(d.value==at&&d.vel==velocity);
        }
        d.target=0;for(int j=0;j<200&&step(j);++j){}
        assert(d.value==0&&d.vel==0);
        d.target=372;for(int j=0;j<200&&step(j);++j){}
        assert(d.value==372&&d.vel==0);
        for(float dpi:{1.f,1.25f,1.5f,2.f}){
            anim::Spring p;p.value=0;p.target=276*dpi;p.stiff=480*stiff;p.damp=.96f;
            auto pin=[&](int i){float was=p.value;
                bool moving=anim::StepPin(p,schedule[i%7],speed,dpi,0,276*dpi);
                float delta=std::fabs(p.value-was);worstPin=std::max(worstPin,delta/dpi);
                assert(delta<=anim::kPinPresentStep*dpi+.001f);assert(p.value>=0&&p.value<=276*dpi);
                return moving;
            };
            for(int j=0;j<7;++j)pin(j);
            p.target=0;for(int j=0;j<200&&pin(j);++j){}
            assert(p.value==0&&p.vel==0);
            p.target=276*dpi;for(int j=0;j<200&&pin(j);++j){}
            assert(p.value==276*dpi&&p.vel==0);
        }
    }
    float alpha=1;
    assert(anim::StepOpacity(alpha,false,.02f)&&alpha<1&&alpha>0);
    const float at=alpha;
    anim::StepOpacity(alpha,true,.01f);assert(alpha>=at&&alpha-at<=.18001f);
    for(int i=0;i<20;++i)anim::StepOpacity(alpha,true,.1f);
    assert(alpha==1);
    for(int i=0;i<20;++i)anim::StepOpacity(alpha,false,.1f);
    assert(alpha==0);
    float rail=0;
    assert(!anim::StepScrollEmphasis(rail,false,.016f)&&rail==0);
    assert(anim::StepScrollEmphasis(rail,true,.016f)&&rail>0&&rail<1);
    const float before=rail;
    assert(anim::StepScrollEmphasis(rail,true,.2f)&&rail-before<=.18001f);
    for(int i=0;i<20;++i)anim::StepScrollEmphasis(rail,true,.016f);
    assert(rail==1&&!anim::StepScrollEmphasis(rail,true,.016f));
    assert(anim::StepScrollEmphasis(rail,false,.016f)&&rail<1&&rail>0);
    for(int i=0;i<20;++i)anim::StepScrollEmphasis(rail,false,.016f);
    assert(rail==0&&!anim::StepScrollEmphasis(rail,false,.016f));
    std::printf("mixed-dt worst drawer %.2f DIP, widget %.2f DIP, fade reversal passed\n",worstDrawer,worstPin);
}
