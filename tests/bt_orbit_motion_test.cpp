#include "bt_orbit_motion.h"
#include <cassert>
#include <cstdio>
#include <initializer_list>

using namespace cove;
int main(){
    for(bool on:{false,true})for(bool want:{false,true}){
        assert(!BtOrbitPending(false,0,100,on,want));
        assert(!BtOrbitPending(false,99,100,on,want));
        assert(!BtOrbitPending(false,100,100,on,want));
        assert(BtOrbitPending(false,101,100,on,want)==(on!=want));
        assert(BtOrbitPending(true,0,100,on,want)); // actual pairing pending
    }
    for(bool allowed:{false,true}){
        assert(!BtOrbitAnimate(allowed,false)); // idle never wakes
        assert(BtOrbitAnimate(allowed,true)==allowed); // scan/pair/connect/disconnect
    }
    BtOrbitMotion motion;
    for(int i=0;i<60;++i)assert(motion.Step(true,false,false,.016f));
    const float runningPhase=motion.phase;
    assert(runningPhase>.24f&&motion.speed==1.f); // visibly turns in under a second
    assert(motion.Step(true,true,false,.016f)&&motion.speed<1.f&&motion.speed>0.f);
    for(int i=0;i<20;++i)motion.Step(true,true,false,.016f);
    assert(motion.speed==0&&motion.phase>runningPhase);
    const float paused=motion.phase;
    for(int i=0;i<20;++i)assert(!motion.Step(true,true,false,.016f)&&motion.phase==paused);
    assert(motion.Step(true,false,false,.016f)&&motion.phase>paused&&motion.speed<1.f);
    const float interrupted=motion.phase;
    assert(!motion.Step(true,false,true,.016f)&&motion.phase==interrupted&&motion.speed==0);
    assert(!motion.Step(false,false,false,60.f)&&motion.phase==interrupted&&motion.speed==0);
    puts("Bluetooth status motion: pending, expired, completed, scanning, idle and restricted-motion policy passed");
}
