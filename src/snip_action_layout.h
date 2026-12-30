#pragma once
#include <algorithm>
#include <array>
namespace cove::snip {
struct Box {float x,y,w,h;};
struct Layout {
    float height;
    Box title,shortcut,folder,area,screen,record;
    std::array<Box,4> delays;
};
constexpr Layout Plan(float width){
    constexpr float pad=12.f,gap=8.f;
    const float inner=(std::max)(1.f,width-2*pad), right=pad+inner;
    const bool compact=width<340.f;
    const float headW=(std::min)(105.f,inner-28.f);
    const float actionY=compact?52.f:38.f;
    const float buttonW=(std::max)(0.f,(inner-gap)/2);
    const float footerY=actionY+40.f;
    const float recW=(std::min)(84.f,inner*.36f);
    const float delayW=(std::min)(37.f,(std::max)(0.f,(inner-recW-18.f)/4));
    Layout l{footerY+34.f,{pad,9,headW,22},
        compact?Box{pad,33,inner,18}:Box{pad+headW,9,(std::max)(0.f,inner-headW-34.f),22},
        {right-26,7,26,26},{pad,actionY,buttonW,34},{pad+buttonW+gap,actionY,buttonW,34},
        {right-recW,footerY,recW,24},{}};
    for(size_t i=0;i<l.delays.size();++i)l.delays[i]={pad+static_cast<float>(i)*(delayW+4.f),footerY,delayW,24};
    return l;
}
}