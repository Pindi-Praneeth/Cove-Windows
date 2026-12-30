#include "interaction_motion.h"
#include "icon_motion.h"
#include "drawer_corner_policy.h"
#include <cassert>
#include <cmath>
#include <cstdio>
int main(){
    for(int i=0;i<=100;++i){
        float progress=i/100.f;
        assert(std::fabs(cove::OverlayUnderlay(progress)+progress-1.f)<.00001f);
        assert(cove::OverlayInteractive(true,progress,false)==(progress>=.95f));
        assert(!cove::OverlayInteractive(false,progress,false));
        assert(!cove::OverlayInteractive(true,progress,true));
    }
    float phase=-1.f;
    assert(!cove::StepSideNav(phase,false,false,.016f)&&phase==0.f);
    for(int i=0;i<6;++i)assert(cove::StepSideNav(phase,true,false,1.f/60));
    assert(phase>.39f&&phase<.41f);
    const float before=phase;
    assert(cove::StepSideNav(phase,false,false,1.f/60)&&phase<before&&phase>0.f);
    for(int i=0;i<20;++i)cove::StepSideNav(phase,true,false,1.f/60);
    assert(phase==1.f);
    for(int i=0;i<15;++i)cove::StepSideNav(phase,false,false,.017f);
    assert(phase==0.f);
    assert(cove::StepSideNav(phase,true,false,.5f)&&phase<.21f);
    assert(!cove::StepSideNav(phase,false,true,.016f)&&phase==0.f);
    assert(cove::TrayLeaveDelay(400,true,true,true)==950);
    assert(cove::TrayLeaveDelay(400,true,true,false)==650);
    assert(cove::TrayLeaveDelay(1200,true,true,true)==1200);
    assert(cove::TrayLeaveDelay(80,false,true,true)==80);
    assert(cove::TrayLeaveDelay(80,true,true,true)==80);
    assert(cove::TrayLeaveDelay(80,true,false,true)==80);
    assert(cove::CompactRevealDelay(0,true,true)==1200);
    assert(cove::CompactRevealDelay(80,true,false)==650);
    assert(cove::CompactRevealDelay(2000,true,true)==2000);
    assert(cove::CompactRevealDelay(80,false,true)==80);
    for(int deadline=0;deadline<2;++deadline)for(int spot=0;spot<2;++spot){
        assert(cove::DodgeShouldContinue(true,true,deadline!=0,spot!=0));
        assert(!cove::DodgeShouldContinue(true,false,deadline!=0,spot!=0));
        assert(cove::DodgeShouldContinue(false,false,deadline!=0,spot!=0)==(deadline||spot));
    }
    // Detached pills keep a path from the monitor edge, not the whole screen.
    assert(cove::FloatingIslandApproach(0,500,1,1000,800,350,40,650,70));
    assert(cove::FloatingIslandApproach(0,500,25,1000,800,350,40,650,70));
    assert(cove::FloatingIslandApproach(0,500,55,1000,800,350,40,650,70));
    assert(!cove::FloatingIslandApproach(0,500,71,1000,800,350,40,650,70));
    assert(!cove::FloatingIslandApproach(0,700,20,1000,800,350,40,650,70));
    assert(cove::FloatingIslandApproach(1,20,400,1000,800,40,250,70,550));
    assert(cove::FloatingIslandApproach(2,980,400,1000,800,930,250,960,550));
    assert(!cove::FloatingIslandApproach(2,999,800,1000,800,930,250,960,550));
    assert(!cove::FloatingIslandApproach(2,900,400,1000,800,930,250,960,550));
    for(float scale:{1.f,1.25f,1.5f,1.75f,2.f,2.5f,3.f,4.f}){
        const int guard=cove::drawer_corner::PixelGuard(scale);
        assert(guard>=cove::drawer_corner::RimDip*.5f*scale+2.5f&&guard<=5);
        for(float radius:{0.f,12.f,26.f,34.f,120.f}){
            const float pixels=radius*scale;
            const int n=cove::drawer_corner::ArcSteps(pixels);
            assert(n>=16&&n<=cove::drawer_corner::MaxArcSteps);
            assert(pixels*(1.f-std::cos(3.14159265f/(4.f*n)))<=.101f);
        }
    }
    float roll=0.f;
    for(int k=0;k<=100;++k){
        const float p=k/100.f;const float next=cove::icon_motion::DateRoll(p);
        assert(next>=roll&&next>=0.f&&next<=1.f);roll=next;
    }
    assert(cove::icon_motion::DateRoll(-1)==0.f&&roll==1.f);
    assert(cove::icon_motion::DateRoll(.5f)==.5f);
    std::puts("Reversible tab motion, date roll, close delays, detached island crossing and DPI rim guard passed");
}
