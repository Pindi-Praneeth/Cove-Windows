#pragma once
#include <cmath>
#include <cstdint>
#include <cwctype>
#include <string_view>

namespace appearance_policy {
// Windows light/dark controls material. A music palette is an accent seed,
// never permission to override high contrast, a preview or the chosen material.
inline constexpr int Material(int manual, bool followWindows, int windowsLook, bool highContrast) {
    return highContrast ? 0 : followWindows && (windowsLook == 0 || windowsLook == 1) ? windowsLook : manual;
}
inline uint64_t AdaptiveCover(bool enabled, bool preview, bool contrast, bool hasTrack, bool playing,
                              bool hasArt, uint64_t cover, float hue, float chroma) {
    return enabled && !preview && !contrast && hasTrack && playing && hasArt && cover &&
        std::isfinite(hue) && std::isfinite(chroma) && chroma >= .08f && chroma <= 1.f ? cover : 0;
}
inline bool PaletteQuery(std::wstring_view query) {
    while (!query.empty() && std::iswspace(query.front())) query.remove_prefix(1);
    while (!query.empty() && std::iswspace(query.back())) query.remove_suffix(1);
    constexpr std::wstring_view word=L"themes";
    if (query.size()!=5 && query.size()!=6) return false;
    for (size_t i=0;i<query.size();++i) if (std::towlower(query[i])!=static_cast<wint_t>(word[i])) return false;
    return true;
}
inline constexpr bool Frosted(int material) { return material == 2 || material == 6; }
// Keep the backdrop under the entire material transition. A solid destination
// still fully covers it on the final frame; high contrast never requests it.
inline constexpr bool Backdrop(bool targetGlass, bool fromGlass, bool nowGlass, bool fading, bool contrast) {
    return !contrast && (targetGlass || (fading && (fromGlass || nowGlass)));
}
}
