#pragma once

#include <algorithm>

namespace cove {
// Agenda fits existing drawer dimensions. Calendar summary is compact, while
// the composer and at least one full task row are protected.
struct NowTasksLayout {
    float events,headingTop,count,fieldTop,listTop,listHeight,composerWidth;
    bool inlineHeading;
};
inline constexpr float kNowTaskComposer=24.f,kNowTaskRow=28.f,kNowTasksMinimum=66.f;
constexpr NowTasksLayout LayoutNowTasks(float h,float w=300.f){
    if(h<kNowTasksMinimum||w<64.f)return {};
    const bool in=w>=235.f;
    const float events=h>=108.f?36.f:h>=88.f?18.f:0.f;
    const float top=events+(events>0?4.f:0.f);
    const float count=!in&&h-top-kNowTaskComposer-5.f>=52.f?18.f:0.f;
    const float fieldTop=top+count;
    const float listTop=fieldTop+kNowTaskComposer+5.f;
    const float fieldW=in?(std::min)(200.f,(std::max)(130.f,w*.58f)):(std::min)(210.f,w);
    return {events,top,count,fieldTop,listTop,h-listTop,fieldW,in};
}
}
