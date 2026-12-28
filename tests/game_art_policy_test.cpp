#include "game_art_policy.h"

#include <array>
#include <iostream>
#include <string>
#include <string_view>

int main() {
    using game_art::ValidCoverKey;
    constexpr std::array<std::wstring_view, 6> valid{
        L"12345", L"0", L"own_18446744073709551615", L"igdb-co123",
        L"igdb-CO_123", L"igdb-a-12"};
    constexpr std::array<std::wstring_view, 15> invalid{
        L"", L"steam:12345", L"own_", L"own_password", L"igdb-", L"igdb-../secret",
        L"igdb-a/b", L"igdb-a\\b", L"..\\folder", L"https://host/12345",
        L"private window title", L"SECRET@example.com", L"igdb-foo:bar",
        L"12345.jpg", L"CON"};
    for (const auto key : valid) if (!ValidCoverKey(key)) return 1;
    for (const auto key : invalid) if (ValidCoverKey(key)) return 2;
    if (ValidCoverKey(std::wstring(129, L'1'))) return 3;
    std::cout << "Local game artwork cache keys: all cases passed\n";
}
