#pragma once
#include <algorithm>
#include <cmath>
#include <limits>

namespace cove::layout {
// All values are DIPs. Keep the insertion stroke tied to the font's line box,
// not to the surrounding search pill or large note editor.
struct CaretLine {float top=0,bottom=0;};
inline CaretLine TextCaret(float clipHeight,float lineTop,float lineHeight,float fontSize){
    const float room=(std::max)(0.f,clipHeight-2.f);
    const float height=(std::min)(room,(std::max)(1.f,(std::min)(
        lineHeight>0.f?lineHeight:fontSize*1.08f,fontSize*1.15f)));
    const float center=lineHeight>0.f?lineTop+lineHeight*.5f:clipHeight*.5f;
    const float top=std::clamp(center-height*.5f,1.f,(std::max)(1.f,clipHeight-1.f-height));
    return {top,top+height};
}
struct CaretBlink {bool show=true;unsigned nextMs=0;};
inline CaretBlink Blink(double now,double origin,unsigned period){
    if(period==(std::numeric_limits<unsigned>::max)())return {};
    if(!period)period=500;
    // System caret period is the time between visibility transitions.
    const double elapsed=(std::max)(0.,(now-origin)*1000.);
    const double phase=std::fmod(elapsed,2.*period);
    const bool show=phase<period;
    const double until=show?period-phase:2.*period-phase;
    return {show,static_cast<unsigned>((std::max)(1.,std::ceil(until)))};
}
inline float ActionWidth(float textWidth,float minimum){
    // sheet::Act uses up to 8 DIP of internal inset on each side.
    return (std::max)(minimum,std::ceil(textWidth)+20.f);
}
inline float ScopeWidth(float textWidth,float available){
    return (std::min)((std::max)(0.f,available),(std::min)(130.f,ActionWidth(textWidth,48.f)));
}
struct Box {float x=0,y=0,w=0,h=0;};
struct WeatherStatus {
    Box title,temperature,detail,icon;
    float tempFont=0,detailFont=0,titleFont=0;
};
// Header, current conditions, and summary each occupy their own vertical row.
// The icon and temperature share only the middle row, in disjoint columns.
inline WeatherStatus StatusWeather(float width,float height){
    WeatherStatus out;
    if(width<=8||height<=8)return out;
    const bool big=height>=180.f;
    const float pad=(std::min)(14.f,(std::min)(width,height)*.10f);
    const float room=width-2.f*pad,inside=height-2.f*pad;
    const float gap=(std::min)(6.f,inside*.045f);
    const float titleH=(std::min)(big?22.f:18.f,inside*.25f);
    const float detailH=(std::min)(big?22.f:18.f,inside*.25f);
    const float bodyH=(std::max)(1.f,inside-titleH-detailH-2.f*gap);
    const float bodyTop=pad+titleH+gap;
    const float iconSize=(std::min)({big?56.f:32.f,bodyH*.88f,room*.36f});
    const float columnGap=(std::min)(8.f,room*.06f);
    out.title={pad,pad,room,titleH};
    out.temperature={pad,bodyTop,(std::max)(1.f,room-iconSize-columnGap),bodyH};
    out.icon={width-pad-iconSize,bodyTop+(bodyH-iconSize)*.5f,iconSize,iconSize};
    out.detail={pad,bodyTop+bodyH+gap,room,detailH};
    out.tempFont=(std::min)(big?50.f:31.f,bodyH*.78f);
    out.detailFont=(std::min)(big?13.f:11.5f,detailH*.75f);
    out.titleFont=(std::min)(big?13.f:11.5f,titleH*.75f);
    return out;
}
}
