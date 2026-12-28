#pragma once
#include <algorithm>

namespace cove {
// Both calendar surfaces use the same number/marker separation, including
// compact rows. All values are device-independent pixels.
struct CalendarDayMetrics {
    float textShift, markerOffset, markerRadius, textSize;
};
constexpr CalendarDayMetrics CalendarDay(float row, float column) {
    const float room=(std::max)(0.f,(std::min)(row,column));
    return {-(std::min)(3.f,room*.13f), room*.30f,
            (std::min)(2.5f,room*.09f),
            (std::clamp)(room*.55f,8.f,13.5f)};
}
constexpr float CalendarFooterHeight=56.f;
struct CalendarFooter {
    float dateY, actionY, refreshW, actionX, actionW;
};
constexpr CalendarFooter LayoutCalendarFooter(float w,float h) {
    const float refreshW=(std::min)(88.f,(std::max)(0.f,w-130.f));
    const float actionX=refreshW>0?refreshW+8.f:0.f;
    return {h-52.f,h-28.f,refreshW,actionX,(std::max)(0.f,w-actionX-4.f)};
}
}
