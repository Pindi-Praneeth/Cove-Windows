#pragma once
#include <algorithm>
#include "anim.h"

namespace cove {
// At most one prior image bundle. Repeated skips keep the dominant visible
// source rather than retaining a queue of already obsolete covers.
struct StageCoverMotion {
    float phase=1.f;
    bool begun=false;
    enum class Previous { None, Current, Retain };
    Previous Retarget(bool instant) {
        const bool first=!begun;
        begun=true;
        if(first||instant){phase=1.f;return Previous::None;}
        const bool keep=phase<.5f;
        phase=0.f;
        return keep?Previous::Retain:Previous::Current;
    }
    bool Step(float dt,bool instant) {
        if(instant)phase=1.f;
        else phase=std::min(1.f,phase+std::clamp(dt,0.f,.05f)/.58f);
        return phase<1.f;
    }
    float Blend() const {return anim::SoftStep(phase);}
};
}
