#pragma once
#include <string>
#include <string_view>

namespace shelfserialize {
// Preserve the v2 escaped field format. Append spans directly, avoiding escaped
// field allocations and copies into larger concatenated records.
inline void AppendEscaped(std::wstring& out, std::wstring_view value) {
    std::size_t from = 0;
    for (std::size_t i = 0; i < value.size(); ++i) {
        const wchar_t c = value[i];
        wchar_t escape = 0;
        switch (c) {
        case L'\\': escape = L'\\'; break;
        case L'\n': escape = L'n'; break;
        case L'\r': escape = L'r'; break;
        case L'\t': escape = L't'; break;
        default: continue;
        }
        out.append(value.substr(from, i - from));
        out.push_back(L'\\');
        out.push_back(escape);
        from = i + 1;
    }
    out.append(value.substr(from));
}
}