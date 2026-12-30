#pragma once
#include <algorithm>
#include <cstdint>
namespace cove {
// One absolute deadline per deliberate hover. A stale queued timer can never
// reveal early; a moving pointer restarts dwell; GPU warm-up waits for intent.
struct HoverIntent {
    std::uint64_t due=0,warmAt=0;
    float x=0,y=0;
    bool warmed=false;
    bool Active()const{return due!=0;}
    void Cancel(){due=warmAt=0;warmed=false;}
    void Arm(std::uint64_t now,std::uint32_t delay,float px,float py){
        x=px;y=py;warmed=false;due=now+(std::max)(1u,delay);
        warmAt=now+(std::min)(150u,(std::max)(1u,delay));
    }
    bool Move(std::uint64_t now,std::uint32_t delay,float px,float py){
        if(!Active()||(px-x)*(px-x)+(py-y)*(py-y)<=36.f)return false;
        const bool keep=warmed;Arm(now,delay,px,py);warmed=keep;return true;
    }
    bool Ready(std::uint64_t now)const{return Active()&&now>=due;}
    bool ShouldWarm(std::uint64_t now)const{return Active()&&!warmed&&now>=warmAt&&now<due;}
    std::uint32_t Next(std::uint64_t now)const{
        if(!Active())return 0;
        const auto until=warmed?due:(std::min)(due,warmAt);
        return until>now?static_cast<std::uint32_t>(until-now):1u;
    }
};
}