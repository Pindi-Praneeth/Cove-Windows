#pragma once
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <string>

namespace safety {
inline bool EditReady(double length, size_t index, size_t steps) {
    return index < steps && std::isfinite(length) && length > 0;
}

inline double Trim(bool start, double at, double from, double to, double length) {
    const double keep = (std::min)(1.0, length);
    if (!std::isfinite(at)) return start ? from : to;
    return start ? (std::clamp)(at, 0.0, (std::max)(0.0, to - keep))
                 : (std::clamp)(at, (std::min)(length, from + keep), length);
}

// Clamp both indices even if accumulated fractional steps round up at the end.
inline void Frame(float* dst, const float* src, size_t frames, size_t channels, double position) {
    if (!frames) return;
    const size_t i = (std::min)(size_t(position), frames - 1);
    const float* a = src + i * channels;
    const float* b = i + 1 < frames ? a + channels : a;
    const float fraction = float(position - i);
    for (size_t c = 0; c < channels; ++c) dst[c] = a[c] + (b[c] - a[c]) * fraction;
}

// The configured providers use literal HTTPS origins and no explicit port.
inline bool NextPage(const std::wstring& configured, std::wstring& next) {
    const auto slash = configured.find(L'/', 8);
    if (!configured.starts_with(L"https://") || slash == std::wstring::npos || slash == 8 ||
        next.empty() || next.starts_with(L"//") ||
        std::any_of(next.begin(), next.end(), [](wchar_t c) { return c <= 32 || c == L'\\' || c == L'#'; })) return false;
    const auto origin = configured.substr(0, slash);
    if (next.front() == L'/') next = origin + next;
    return next.starts_with(origin + L"/");
}

template<class Taken>
std::wstring CaptureName(const std::wstring& stem, const std::wstring& ext, int limit, Taken taken) {
    for (int i = 1; i <= limit; ++i) {
        std::wstring path = stem + (i == 1 ? L"" : L" (" + std::to_wstring(i) + L")") + ext;
        if (!taken(path)) return path;
    }
    return {};
}
}
