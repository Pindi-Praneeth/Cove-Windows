#pragma once
#include <algorithm>
#include <cmath>
namespace cove::drawer_corner {
// The outer glass rim is a centered vector stroke. A hard HWND region
// must retain its fractional-pixel coverage instead of rasterizing the rim.
inline constexpr float RimDip=1.2f;
inline int PixelGuard(float scale) {
    // Half the rim, half a pixel of vertex quantization, a physical
    // antialias pixel and a GDI scanline quantization pixel. Tight and bounded.
    return std::clamp(static_cast<int>(std::ceil(RimDip*.5f*scale+2.5f)),2,8);
}
inline constexpr int MaxArcSteps=64;
inline int ArcSteps(float radiusPixels) {
    // Quarter-circle chord error below 0.1 physical px at normal DPI.
    return std::clamp(static_cast<int>(std::ceil(.556f*std::sqrt(std::max(0.f,radiusPixels)/.1f))),16,MaxArcSteps);
}
}
