#pragma once
#include <cstdint>
#include <algorithm>
#include <cmath>

namespace cove {
// Device state is authoritative. A stale requested state/deadline must not
// keep a spinner alive after completion or expiration.
inline bool BtOrbitPending(bool pairing,std::uint64_t until,std::uint64_t now,bool connected,bool wanted) {
    return pairing || (until>now && connected!=wanted);
}

// A discovery/pending operation can request ambient status frames.
// The caller supplies a fully visible, unblocked surface with motion allowed.
inline bool BtOrbitAnimate(bool motionAllowed,bool activeOperation) {
    return motionAllowed&&activeOperation;
}
// Integrate a small constant angular velocity with a finite eased pause. No
// wall-clock phase: a hidden/reopened sheet never teleports to catch up.
struct BtOrbitMotion {
    float phase=0.f,speed=0.f;
    bool Step(bool allowed,bool pause,bool interacting,float dt){
        if(!allowed){speed=0.f;return false;}
        // Press, capture, scroll and keyboard actions freeze the hit geometry
        // immediately. A hover-only stop decelerates over ~0.23 s.
        if(interacting){speed=0.f;return false;}
        const float goal=pause?0.f:1.f;
        dt=(std::clamp)(dt,0.f,.10f);
        const float old=speed;
        const float quantum=dt*(pause?5.f:2.5f);
        speed=goal>speed?(std::min)(goal,speed+quantum):(std::max)(goal,speed-quantum);
        constexpr float turn=6.28318530718f;
        phase=std::fmod(phase+(old+speed)*.5f*dt*(turn/18.f),turn);
        return speed>0.f||old>0.f;
    }
};
}
