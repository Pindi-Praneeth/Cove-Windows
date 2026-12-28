#pragma once
#include <algorithm>

namespace now_media {
struct Layout {
    float pad=0,art=0,artTop=0,x=0,w=0;
    float statusTop=0,statusH=0,titleTop=0,titleH=0,artistTop=0,artistH=0;
    float pinX=0,pinY=0,pinSize=0,statusW=0,titleW=0,artistW=0;
    float controlsTop=0,playSize=0,sideSize=0,prevX=0,playX=0,nextX=0;
    float seekTop=0,seekH=0;
};
inline Layout Arrange(float width,float height,bool /*seek*/,bool pin) {
    Layout o;
    if(width<1.f||height<1.f)return o;
    o.pad=(std::min)(width*.1f,height<100.f?5.5f:height<150.f?9.f:16.f);
    const float innerH=(std::max)(0.f,height-2*o.pad);
    const float innerW=(std::max)(0.f,width-2*o.pad);
    const float gap=height<100.f?8.f:12.f;
    const float minText=height>=150.f?140.f:112.f;
    o.art=(std::min)(innerH,(std::max)(0.f,innerW-gap-minText));
    if(o.art<30.f)o.art=0.f;
    o.artTop=(height-o.art)*.5f;
    o.x=o.pad+(o.art>0.f?o.art+gap:0.f);
    o.w=(std::max)(0.f,width-o.pad-o.x);
    const bool slim=height<140.f;
    const float titleH=slim?18.f:24.f,artistH=slim?14.f:18.f;
    const float seekH=slim?12.f:18.f;
    const float wantedPlay=height>=150.f?42.f:height>=140.f?34.f:height>=115.f?32.f:28.f;
    const float play=(std::min)(wantedPlay,(o.w-8.f)/3.f);
    const float tinyText=(std::min)(titleH,innerH);
    o.titleH=(std::max)(0.f,tinyText);
    float block=o.titleH;
    if(innerH>=block+artistH+2.f){o.artistH=artistH;block+=2.f+artistH;}
    if(play>=28.f&&innerH>=block+play+3.f){
        o.playSize=play;o.sideSize=play-4.f;
        const float span=3.f*play+8.f;
        o.prevX=o.x+(std::max)(0.f,(o.w-span)*.5f)+o.sideSize*.5f;
        o.playX=o.prevX+play+6.f;
        o.nextX=o.playX+play+6.f;
        block+=3.f+play;
    }
    if(o.playSize>0.f&&innerH>=block+seekH+2.f){o.seekH=seekH;block+=2.f+seekH;}
    if(o.playSize>0.f&&innerH>=block+18.f){o.statusH=16.f;block+=18.f;}
    float y=(height-block)*.5f;
    o.statusTop=y;
    if(o.statusH>0.f)y+=o.statusH+2.f;
    o.titleTop=y;y+=o.titleH;
    o.artistTop=y+2.f;if(o.artistH>0.f)y=o.artistTop+o.artistH;
    o.controlsTop=y+3.f;if(o.playSize>0.f)y=o.controlsTop+o.playSize;
    o.seekTop=y+2.f;
    o.statusW=o.titleW=o.artistW=o.w;
    if(pin&&o.w>=58.f&&o.titleH>=16.f&&innerH>=24.f){
        o.pinSize=24.f;o.pinX=width-o.pad-o.pinSize*.5f;
        o.pinY=o.statusH>0.f?o.statusTop+o.pinSize*.5f:o.titleTop+o.pinSize*.5f;
        const float top=o.pinY-o.pinSize*.5f,bottom=o.pinY+o.pinSize*.5f;
        const auto textW=[&](float row,float h){return h>0.f&&row<bottom&&row+h>top?o.w-o.pinSize-4.f:o.w;};
        o.statusW=textW(o.statusTop,o.statusH);o.titleW=textW(o.titleTop,o.titleH);
        o.artistW=textW(o.artistTop,o.artistH);
        if(o.playSize>0.f&&o.controlsTop<bottom)o.pinSize=0.f; // only transient, never overlap live transport
    }
    return o;
}
}
