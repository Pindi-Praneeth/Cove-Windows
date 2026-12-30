#include "primary_nav_order.h"
#include "icon_motion.h"
#include <cassert>
#include <iostream>
int main(){
 const std::vector<int> original{0,9,5,10,14,12};
 assert(cove::primary_nav::Normalize({99,12,12,5},original)==(std::vector<int>{12,5,0,9,10,14}));
 for(int from=0;from<6;++from)for(int to=0;to<6;++to){
    auto order=original;auto ok=cove::primary_nav::Move(order,from,to);assert(ok==(from!=to));
    assert(order[to]==original[from]);assert(cove::primary_nav::Normalize(order,original)==order);
 }
 auto order=original;assert(!cove::primary_nav::Move(order,0,9)&&order==original);
 assert(!cove::primary_nav::CueActive(false,false,0.2,0.0));
 assert(!cove::primary_nav::CueActive(true,true,0.2,0.0));
 assert(cove::primary_nav::CueActive(true,false,0.2,0.0));
 assert(cove::primary_nav::CueOffset(true,false,0.13,0.0,0)!=0.f);
 assert(std::abs(cove::primary_nav::CueOffset(true,false,0.13,0.0,0))<=1.8f);
 assert(cove::primary_nav::CueOffset(true,false,0.65,0.0,0)==0.f);
 for(bool slim:{false,true})for(bool launch:{false,true})for(float height:{26.f,34.f,42.f,58.f}){
    const auto c=cove::primary_nav::Commands(slim,launch,height);
    const float center=slim?(launch?68.f:34.f):126.f;
    assert(c.findW>0 && c.findH>0 && c.findH<=height-4.f);
    assert(c.findOffset-c.findW/2>=-center/2 && c.findOffset+c.findW/2<=center/2);
    if(launch){
        assert(c.launchW>0 && c.launchH>0 && c.launchH<=height-4.f);
        assert(c.findOffset+c.findW/2+4.f<=c.launchOffset-c.launchW/2);
        assert(c.launchOffset+c.launchW/2<=center/2);
        assert(c.launchLabel==(!slim && height>=38.f));
    }
 }
 cove::primary_nav::Hold hold;
 using HR=cove::primary_nav::HoldResult;
 hold.Begin(5,0);assert(hold.Advance(5,.20,true,true,0)==HR::Pending);
 assert(hold.Advance(5,.449,true,true,0)==HR::Pending);
 assert(hold.Advance(5,.45,true,true,0)==HR::Enter);
 assert(hold.Advance(5,1,true,true,0)==HR::None);
 hold.Begin(5,1);assert(hold.Advance(5,1.1,false,true,0)==HR::None);
 hold.Begin(5,2);assert(hold.Advance(5,2.1,true,true,10)==HR::None);
 hold.Begin(5,3);assert(hold.Advance(5,3.1,true,false,0)==HR::None);
 hold.Begin(5,4);assert(hold.Advance(4,4.5,true,true,0)==HR::None);
 assert(hold.Advance(5,4.5,true,true,0)==HR::Enter);
 cove::icon_motion::State motion;
 assert(motion.Phase(1,0,false)<0);
 motion.Start(1,10);assert(motion.Phase(1,10,false)==0.f);
 assert(motion.Phase(2,10.05,false)<0);
 assert(motion.Phase(1,10.11,false)>.49f);
 assert(cove::icon_motion::Pulse(motion.Phase(1,10.11,false))>.99f);
 motion.Start(2,10.12);assert(motion.Phase(1,10.13,false)<0);
 assert(motion.Phase(2,10.34+.001,false)<0&&motion.id==0);
 motion.Start(2,11);assert(motion.Phase(2,11.1,true)<0&&motion.id==0);
 motion.Start(3,12);assert(motion.Phase(3,11.99,false)<0&&motion.id==0);
 assert(cove::icon_motion::Pulse(-1)==0.f&&cove::icon_motion::Pulse(1)==0.f);
 std::cout<<"36 nav reorder permutations, held gesture and finite single-icon motion passed\n";
}