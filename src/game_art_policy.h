#pragma once
#include <string_view>

// Only recognized, flat cache keys are accepted. No paths, URLs or display labels.
namespace game_art {
inline bool Digits(std::wstring_view key) {
    if (key.empty()) return false;
    for (wchar_t ch : key) if (ch < L'0' || ch > L'9') return false;
    return true;
}
inline bool ValidCoverKey(std::wstring_view key) {
    if (key.empty() || key.size() > 128) return false;
    if (key.starts_with(L"own_")) return Digits(key.substr(4));
    if (key.starts_with(L"igdb-")) {
        key.remove_prefix(5);
        if (key.empty()) return false;
        for (wchar_t ch : key)
            if (!((ch >= L'a' && ch <= L'z') || (ch >= L'A' && ch <= L'Z') ||
                  (ch >= L'0' && ch <= L'9') || ch == L'_' || ch == L'-')) return false;
        return true;
    }
    return Digits(key); // Steam application's numeric ID
}
}
