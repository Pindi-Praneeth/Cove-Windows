#pragma once
#include "completion.h"
#include "gfx.h"

inline void DrawCompletionSparks(Canvas& target,Color accent,float x,float y,finish::Phase phase,float flank=0.f) {
    if(phase.opacity<=0)return;
    const auto ink=accent.Alpha(phase.opacity);
    for(float sideSign:{-1.f,1.f}){
        for(int i=0;i<3;++i){
            const float dx=sideSign*(flank+6.f+i*6.f+phase.spread*(8.f+4.f*i));
            const float dy=(i==1?-4.f:2.f)*phase.spread;
            target.Line({x+dx,y+dy},{x+dx+sideSign*2.5f,y+dy*1.4f},ink,1.7f,false);
        }
    }
}
