#pragma once
#include <cmath>
#include <algorithm>

namespace anim {

inline float Clamp01(float v) { return v < 0 ? 0 : (v > 1 ? 1 : v); }

inline bool Approach(float& value, float target, float rate, float dt, float eps = 0.0005f) {
    value += (target - value) * (1 - std::exp(-rate * dt)); // frame-rate independent exp ease
    if (std::fabs(target - value) < eps) {
        value = target; // snap so callers can stop ticking
        return false;
    }
    return true;
}

inline float SoftStep(float t) { t=Clamp01(t);return t*t*(3-2*t); }
// The drop zone has one envelope from entry through acknowledgement and fade.
// The hit region is intentionally independent of this paint-only animation.
struct ShelfMotion {
    float enter=1, alpha=1, success=0;
};
inline ShelfMotion ShelfDropMotion(float entryMs, float successMs, bool accepted, bool reduced, bool cancelled=false) {
    if(reduced)return {1,accepted||cancelled?0.f:1.f,accepted?1.f:0.f};
    const float enter=SoftStep(entryMs/180.f);
    const float exit=accepted?SoftStep((successMs-140.f)/340.f):cancelled?SoftStep(successMs/180.f):0.f;
    return {enter,enter*(1-exit),accepted?SoftStep(successMs/110.f):0.f};
}

struct Spring {
    float value = 0, vel = 0, target = 0;
    float stiff = 320;
    float damp = 0.62f; // damping ratio, <1 gives the drip bounce

    // A bounded contextual transition preserves the current pose and velocity
    // on retargeting, but never travels past its destination.
    bool StepBounded(float dt) {
        const float previous = value;
        const bool moving = Step(dt);
        if ((previous <= target && value > target) || (previous >= target && value < target)) {
            value = target; vel = 0; return false;
        }
        return moving;
    }

    // Only native surfaces with costly presentation use this governor.
    // Never consume a long frame's backlog as a huge geometry jump. Retargets
    // keep their current visual position and bounded signed velocity.
    bool StepPresented(float dt,float maxSpeed,float maxStep,float low,float high) {
        if(value==target){vel=0;return false;}
        const float origin=value;
        const float left=(std::max)(low,origin-maxStep),right=(std::min)(high,origin+maxStep);
        const float c=2*damp*std::sqrt(stiff);
        dt=(std::clamp)(dt,0.f,1.f/30.f);
        vel=(std::clamp)(vel,-maxSpeed,maxSpeed);
        while(dt>0.f) {
            const float s=(std::min)(dt,1.f/240.f);
            vel=(std::clamp)(vel+(stiff*(target-value)-c*vel)*s,-maxSpeed,maxSpeed);
            const float next=value+vel*s;
            if(target>=left&&target<=right&&((value<=target&&next>=target)||(value>=target&&next<=target))){
                value=target;vel=0;return false;
            }
            value=(std::clamp)(next,left,right);
            if(next!=value){
                if(value==low||value==high)vel=0; // never build momentum beyond a physical edge
                break; // a present budget is spent; don't catch up next frame
            }
            dt-=s;
        }
        if(target>=left&&target<=right&&std::fabs(target-value)<.2f&&std::fabs(vel)<3.f){value=target;vel=0;return false;}
        return true;
    }

    bool Step(float dt) {
        const float sub = 1.0f / 240; // fixed substeps keep it stable on long frames
        const float c = 2 * damp * std::sqrt(stiff); // ratio to real damping coeff
        while (dt > 0) {
            float s = dt < sub ? dt : sub;
            vel += (stiff * (target - value) - c * vel) * s; // hooke pull minus drag
            value += vel * s; // semi-implicit euler
            dt -= s;
        }
        if (std::fabs(target - value) < 0.2f && std::fabs(vel) < 3) { // settled, sub-pixel and slow
            value = target;
            vel = 0;
            return false;
        }
        return true;
    }
};

inline constexpr float kDrawerPresentStep=54.f;
inline constexpr float kPinPresentStep=30.f;
inline bool StepDrawer(Spring& spring,float dt,float speed,float depth) {
    // Default 1800 dip/s: about 30 dip at 60 Hz, maximum 54 at a late present.
    return spring.StepPresented(dt*speed,1800.f*speed,kDrawerPresentStep,0.f,(std::max)({depth,spring.target,spring.value}));
}
inline bool StepPin(Spring& spring,float dt,float speed,float dpi,float lo,float hi) {
    return spring.StepPresented(dt*speed,1250.f*dpi*speed,kPinPresentStep*dpi,lo,hi);
}

// Reversible opacity from the last applied alpha; direction switches never
// reset to the opposite endpoint. Bound a slow WM_TIMER wake's visual step.
inline bool StepOpacity(float& alpha,bool show,float dt,float rate=7.5f) {
    const float target=show?1.f:0.f;
    const float step=(std::min)(.18f,(std::max)(0.f,dt)*rate);
    if(std::fabs(target-alpha)<=step){alpha=target;return false;}
    alpha+=std::clamp(target-alpha,-step,step);
    return true;
}

// A narrow scrollbar expands only while interacting, with finite settlement.
inline bool StepScrollEmphasis(float& value,bool show,float dt){
    return StepOpacity(value,show,dt,show?11.f:5.f);
}

inline float Bezier(float x1, float y1, float x2, float y2, float x) {
    if (x <= 0) return 0;
    if (x >= 1) return 1;
    auto sample = [](float a, float b, float t) { float u = 1 - t; return 3 * u * u * t * a + 3 * u * t * t * b + t * t * t; };
    float lo = 0, hi = 1, t = x;
    for (int i = 0; i < 24; ++i) { // bisect curve param t for given x
        if (sample(x1, x2, t) < x) lo = t; else hi = t;
        t = (lo + hi) / 2;
    }
    return sample(y1, y2, t);
}

inline float EaseOut(float t) { return Bezier(0.05f, 0.7f, 0.1f, 1.0f, t); } // fast start, long soft tail

}
