#pragma once
#include <array>
#include <cstddef>
#include <string>
#include <string_view>

namespace shelfparse {
using View = std::wstring_view;
constexpr std::size_t kRecordFields = 13; // largest known v2 record

struct Fields {
    std::array<View, kRecordFields> values{};
    std::size_t count = 0;
    std::size_t size() const noexcept { return count; }
    View operator[](std::size_t i) const noexcept { return values[i]; }
};

// Views live only for the synchronous parse callback. Keep exactly the fields
// recognized by the existing parser; canonical round-trip validation still
// detects unknown extra data. Empty and trailing fields are preserved.
inline Fields Split(View line) {
    Fields result;
    for (std::size_t at = 0; result.count < kRecordFields;) {
        const auto end = line.find(L'\t', at);
        result.values[result.count++] = line.substr(at, end == View::npos ? View::npos : end - at);
        if (end == View::npos) break;
        at = end + 1;
    }
    return result;
}

template <class Fn> void Lines(View all, Fn fn) {
    for (std::size_t at = 0; at < all.size();) {
        auto end = all.find(L'\n', at);
        if (end == View::npos) end = all.size();
        fn(all.substr(at, end - at));
        at = end + 1;
    }
}

// Preserve every byte of the legacy decoding policy, including unknown
// escapes and the trailing backslash. Materialize only the owned output.
inline std::wstring Unescape(View s) {
    const auto first = s.find(L'\\');
    if (first == View::npos) return std::wstring(s);
    std::wstring out;
    out.reserve(s.size());
    for (std::size_t i = 0; i < s.size(); ++i) {
        if (s[i] != L'\\' || i + 1 == s.size()) {
            out += s[i];
            continue;
        }
        const wchar_t e = s[++i];
        out += e == L'n' ? L'\n' : e == L'r' ? L'\r' : e == L't' ? L'\t' : e;
    }
    return out;
}
}
