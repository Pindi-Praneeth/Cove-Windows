#pragma once
#include <cmath>
#include <algorithm>

namespace cove::islandfit {
// Keep fixed decorations in the lane unless their real budget cannot fit.
// The independent reserved width avoids float subtraction/cancellation.
inline float TitleWidth(float requested,float minimum,float inner,double reserved) {
    const double room=static_cast<double>(inner)-reserved;
    if(room<=minimum)return minimum;
    if(room>=requested)return requested;
    float width=static_cast<float>(room);
    if(static_cast<double>(width)>room)width=std::nextafter(width,0.f);
    return width;
}
// Use the measured title, bounded by the available lane, rather than a
// fixed 40% of the island; only hover may request the full 800 DIP.
inline float SongDemand(float measured,float scale,bool full){
    return std::clamp(measured,68.f*scale,(full?800.f:420.f)*scale);
}
// Smaller than a hundredth of a DIP, and smaller than native bounds tolerance.
inline bool Overflows(double total,float inner) {
    return total>static_cast<double>(inner)+.01;
}
}
