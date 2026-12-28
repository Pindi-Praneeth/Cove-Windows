#pragma once
#include "anim.h"
#include <cstdint>
namespace cove {
// Keep the prior surface present until the new surface has actually faded in.
inline float OverlayUnderlay(float phase){return 1.f-std::clamp(phase,0.f,1.f);}
inline bool OverlayInteractive(bool open,float phase,bool covered){return open&&phase>=.95f&&!covered;}
// One shared six-tab transition. Reversal continues from the current pose.
inline bool StepSideNav(float& phase,bool sides,bool instant,float dt){
    const float target=sides?1.f:0.f;
    if(phase<0.f||instant){phase=target;return false;}
    const float step=std::clamp(dt,0.f,.05f)/.25f;
    if(std::fabs(target-phase)<=step){phase=target;return false;}
    phase+=target>phase?step:-step;return true;
}
// Keep explicit non-default delays. A contextual interactive drawer gets a
// brief pointer crossing grace; native/legacy behavior remains configured.
// A detached compact island has a real air gap. Give the first presented
// frame and the pointer time to meet, even with an aggressive close setting.
inline uint32_t CompactRevealDelay(uint32_t configured,bool floating,bool first){
    return floating?std::max(configured,first?1200u:650u):configured;
}
// Alt-hover is a temporary accessibility gesture, never a latched dismissal.
// Middle-click/flick keep their original dwell-and-pointer rule.
constexpr bool DodgeShouldContinue(bool altHover,bool held,bool beforeDeadline,bool pointerAtSpot){
    return held||(!altHover&&(beforeDeadline||pointerAtSpot));
}
// This is a logical hover corridor only, not a native hit region. Use local
// screen DIPs so top, left and right placements and DPI share the same rule.
inline bool FloatingIslandApproach(int edge,float x,float y,float w,float h,
                                   float left,float top,float right,float bottom){
    if(x<0||y<0||x>=w||y>=h)return false;
    if(edge==0)return x>=left&&x<right&&y<bottom;
    if(edge==1)return y>=top&&y<bottom&&x<right;
    if(edge==2)return y>=top&&y<bottom&&x>=left;
    return false;
}
inline uint32_t TrayLeaveDelay(uint32_t configured,bool contextual,bool opened,bool controls){
    if(!contextual||!opened||configured!=400u)return configured;
    return std::max(configured,controls?950u:650u);
}
}
