#pragma once
#include <cstdint>
#include <cmath>
namespace cove::icon_motion {
inline constexpr double kSeconds=.22;
// Exactly one bounded cue per Ui. No allocations, per-icon maps or idle callbacks.
struct State {
    uint32_t id=0; double started=0;
    void Clear(){id=0;started=0;}
    void Start(uint32_t which,double now){id=which;started=now;}
    float Phase(uint32_t which,double now,bool reduced){
        if(reduced){Clear();return -1.f;}
        if(!id||now<started||now-started>=kSeconds){Clear();return -1.f;}
        return id==which?static_cast<float>((now-started)/kSeconds):-1.f;
    }
};
// One complete roll of the same day number, clipped inside its calendar face.
inline float DateRoll(float phase){
    if(phase<=0.f||phase>=1.f)return phase>=1.f?1.f:0.f;
    return phase*phase*(3.f-2.f*phase);
}
inline float Pulse(float phase){return phase>0.f&&phase<1.f?std::sin(phase*3.14159265358979323846f):0.f;}
}