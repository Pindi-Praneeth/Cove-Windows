#pragma once
#include <cstdint>

namespace finish {
enum class Kind { Tour, Timer, Focus };
struct Phase { float opacity=0, spread=0; bool moving=false; };
struct Cue {
    Kind kind=Kind::Tour;
    uint64_t start=0;
    bool banner=false;
    void Begin(Kind event,uint64_t stamp,bool peek) { *this={event,stamp,peek}; }
    Phase Frame(uint64_t now,bool peek,bool visible,uint64_t owner,bool calm) {
        if(!start || !visible || peek!=banner || start!=owner || now<start || now-start>=640) {
            start=0;
            return {};
        }
        if(calm)return {1,.55f,false};
        const float t=static_cast<float>(now-start)/640.f;
        return {1-t*t,t*(2-t),true};
    }
};
constexpr bool Work(bool rest,bool skipped) { return !rest && !skipped; }
// Select exactly one visible attention surface. A tucked floating widget
// is not an alternative notification destination and is never summoned.
constexpr bool CanPeekCompletion(bool drawerOpen,bool temporarilyHidden,bool unseen,bool hidden) {
    return !drawerOpen&&!temporarilyHidden&&!unseen&&!hidden;
}
constexpr bool CountdownEnding(bool running,bool paused,double remaining,double total) {
    return running&&!paused&&remaining>0&&total>0&&remaining<=60&&remaining<=total*.1;
}
}
