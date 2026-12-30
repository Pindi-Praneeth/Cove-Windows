#include "../src/shelf_serialize_escape.h"
#include <cassert>
#include <iostream>
#include <random>
#include <string>

static std::wstring Legacy(const std::wstring& s) {
    std::wstring o;
    o.reserve(s.size());
    for (wchar_t c : s) {
        if (c == L'\\') o += L"\\\\";
        else if (c == L'\n') o += L"\\n";
        else if (c == L'\r') o += L"\\r";
        else if (c == L'\t') o += L"\\t";
        else o += c;
    }
    return o;
}
int main() {
    std::mt19937 rng(9503);
    const std::wstring alphabet = L"abc XYZ\\\t\r\n\u03a9\u4e2d";
    for (unsigned n = 0; n < 4000; ++n) {
        std::wstring value;
        const auto len = rng() % 1000;
        for (unsigned i = 0; i < len; ++i) value += alphabet[rng() % alphabet.size()];
        std::wstring result = L"prefix\t";
        shelfserialize::AppendEscaped(result, value);
        result += L"\nsuffix";
        assert(result == L"prefix\t" + Legacy(value) + L"\nsuffix");
    }
    std::wstring large(2 * 1024 * 1024, L'x');
    large[0] = L'\\'; large[large.size() / 2] = L'\t'; large.back() = L'\n';
    std::wstring result;
    shelfserialize::AppendEscaped(result, large);
    assert(result == Legacy(large));
    std::wstring empty = L"keep";
    shelfserialize::AppendEscaped(empty, {});
    assert(empty == L"keep");
    std::cout << "4002 exact legacy escape comparisons passed\n";
}