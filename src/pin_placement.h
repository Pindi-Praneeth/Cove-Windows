#pragma once
#include "monitor_placement.h"

namespace cove {
// Normalize travel, not the entire screen. The same fraction still fits
// after a taskbar move, DPI change or fallback to a smaller monitor.
inline constexpr int PinUnits = 10000;
inline int PinFraction(int pos, int lo, int hi, int size) {
    const int travel = hi - lo - size;
    if (travel <= 0) return 0;
    const auto offset = (std::clamp)(pos - lo, 0, travel);
    return static_cast<int>((1LL * offset * PinUnits + travel / 2) / travel);
}
inline int PinCoordinate(int fraction, int lo, int hi, int size) {
    const int travel = (std::max)(0, hi - lo - size);
    const auto units = (std::clamp)(fraction, 0, PinUnits);
    return lo + static_cast<int>((1LL * units * travel + PinUnits / 2) / PinUnits);
}
struct PinPlacement {
    std::wstring monitor;
    int x = 0, y = 0;
    std::wstring Encode() const {
        return monitor + L"\t" + std::to_wstring(x) + L"\t" + std::to_wstring(y);
    }
    static PinPlacement Decode(const std::wstring& text) {
        const auto a = text.find(L'\t');
        if (a == std::wstring::npos || !ValidMonitorId(text.substr(0,a))) return {};
        const auto b = text.find(L'\t',a+1);
        int x = 0, y = 0;
        if (b == std::wstring::npos || !PlacementNumber(text.substr(a+1,b-a-1),x) ||
            !PlacementNumber(text.substr(b+1),y) || x < 0 || x > PinUnits || y < 0 || y > PinUnits) return {};
        return {text.substr(0,a),x,y};
    }
};
struct PinEdge {
    int shown, hidden;
    int Preview(int width) const {
        return hidden < shown ? (std::min)(shown,hidden+width) : (std::max)(shown,hidden-width);
    }
};
inline PinEdge PinEdgeAt(int side, int left, int right, int width, int rail) {
    return side == 1 ? PinEdge{left, left-width+rail} : PinEdge{right-width, right-rail};
}
}
