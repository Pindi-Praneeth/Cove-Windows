#pragma once
#include <algorithm>
#include <array>
#include <cmath>

namespace cove {
// DIP geometry shared by the actual paint path and deterministic verification.
// In Performance only, CPU owns the upper lane, RAM the lower lane. Each
// fills bottom-up from its own baseline, never from a combined utilization.
inline constexpr int QuantizedPinFull=128;
inline constexpr float PinMediaRailProgress(bool track,bool durationKnown,float progress){
    return !track?-1.f:durationKnown?progress:0.f;
}
inline int QuantizePinMeter(float value) {
    return !std::isfinite(value)||value<0.f ? -1 :
        static_cast<int>(std::lround(std::clamp(value,0.f,1.f)*QuantizedPinFull));
}
inline constexpr float PinMeterFraction(int sample) {
    return static_cast<float>(std::clamp(sample,0,QuantizedPinFull))/QuantizedPinFull;
}
struct PinRailSegment {
    float top=0, height=0, fillTop=0, fillHeight=0;
};
struct PinRailLayout {
    std::array<PinRailSegment,2> segments{};
    int count=0;
};
inline constexpr PinRailSegment MakePinRailSegment(float top,float height,int sample) {
    const float fill=height*PinMeterFraction(sample);
    return {top,height,top+height-fill,fill};
}
inline constexpr PinRailLayout BuildPinRail(float height,bool performance,int cpu,int ram) {
    const float top=3.f, available=std::max(0.f,height-2.f*top);
    if(!performance)
        return {{{MakePinRailSegment(top,available,cpu),{}}},1};
    const float gap=std::min(4.f,available);
    const float lane=(available-gap)/2.f;
    return {{{MakePinRailSegment(top,lane,cpu),MakePinRailSegment(top+lane+gap,lane,ram)}},2};
}
} // namespace cove
