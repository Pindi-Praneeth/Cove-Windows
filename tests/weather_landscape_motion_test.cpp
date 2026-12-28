#include "weather_landscape_motion.h"
#include <cassert>
#include <cstdio>
#include <initializer_list>

using cove::LandscapeMotion;
int main() {
    const auto still=[](LandscapeMotion::IconPose pose){
        return pose.dx==0.f && pose.dy==0.f && pose.degrees==0.f;
    };
    const LandscapeMotion::Frame sample{1.5f,true};
    assert(sample.Icon(0,false).degrees>0 && sample.Icon(0,true).degrees<0);
    assert(sample.Icon(45,false).dx>0 && sample.Icon(45,false).dy==0);
    assert(sample.Icon(2,false).dy<0 && sample.Icon(61,false).dy>0);
    assert(sample.Icon(73,false).degrees>0 && sample.Icon(95,false).dy<0);
    for (int code : {0,1,2,3,45,48,51,61,71,77,85,86,95,99}) {
        LandscapeMotion m;
        assert(still(m.Step(0,1,true,code,false,true).Icon(code,false)));
        for(int step=1;step<360;++step){
            const auto pose=m.Step(step/60.,1,true,code,false,true).Icon(code,false);
            assert(std::abs(pose.dx)<=2.5f && std::abs(pose.dy)<=1.6f && std::abs(pose.degrees)<=24.f);
        }
        assert(still(m.Step(6,1,true,code,false,true).Icon(code,false)));
        assert(still(m.Step(7,2,true,code,false,false).Icon(code,false)));
        assert(still(m.Step(8,3,true,code,false,true,false).Icon(code,false)));
    }
    for (int code : {0, 1, 2, 3, 45, 61, 73, 95}) {
        for (bool night : {false, true}) {
            LandscapeMotion motion;
            const auto start = motion.Step(0, 1, true, code, night, true);
            assert(start.wake && start.time == 0 && start.pulse() == 0);
            const auto midway = motion.Step(3, 1, true, code, night, true);
            assert(midway.wake && midway.time == 3 && midway.pulse() == 1);
            const auto end = motion.Step(6, 1, true, code, night, true);
            assert(!end.wake && end.time == 6 && end.pulse() == 0);
            assert(!motion.Step(1000, 1, true, code, night, true).wake);
            assert(motion.Step(1001, 2, true, code, night, true).wake);
            assert(motion.Step(1002, 2, true, code, !night, true).time == 0);
            assert(!motion.Step(1003, 2, true, code, !night, false).wake);
            assert(!motion.Step(1004, 2, true, code, !night, true).wake);
        }
    }
    LandscapeMotion motion;
    assert(!motion.Step(1, 1, false, 0, false, true).wake);
    assert(motion.Step(2, 1, true, 0, false, true).wake);
    assert(motion.Step(3, 1, true, 2, false, true).time == 0);
    assert(!motion.Step(2, 1, true, 2, false, true).wake);
    assert(!motion.Step(7, 1, true, 2, false, true).wake);
    assert(!motion.Step(8, 2, true, 2, false, false).wake);
    assert(!motion.Step(9, 2, true, 2, false, true).wake);
    assert(!motion.Step(10, 3, true, 2, false, true, false).wake);
    assert(motion.Step(50, 3, true, 2, false, true).time == 0);
    assert(!motion.Step(51, 3, true, 2, false, true, false).wake);
    assert(!motion.Step(60, 3, true, 2, false, true).wake);
    puts("Weather motion: all conditions, day/night, bounded entrance, actual visits, restrict/restore and clock rollback passed");
}
