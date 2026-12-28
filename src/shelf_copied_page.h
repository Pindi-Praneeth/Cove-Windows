#pragma once
#include "shelf_link_preview.h"
#include <charconv>

namespace sys::linkpreview {
// CF_HTML byte offsets refer to the complete UTF-8 payload, including its
// ASCII header. Only the document whose SourceURL matches this exact card
// may contribute a page title or description. Never follow a copied URL.
inline Metadata CopiedPage(V raw, V expected) {
    const auto url = Eligible(expected);
    if (!url || raw.size() > MaxHead || !raw.starts_with("Version:")) return {};
    constexpr size_t headerLimit = 4096;
    size_t pos = 0, start = V::npos, end = V::npos, first = V::npos, last = V::npos;
    V source;
    while (pos < start && pos < headerLimit) {
        const auto nl = raw.find('\n', pos);
        if (nl == V::npos || nl >= headerLimit) return {};
        V line = raw.substr(pos, nl - pos);
        pos = nl + 1;
        if (line.ends_with('\r')) line.remove_suffix(1);
        const auto colon = line.find(':');
        if (colon == V::npos) return {};
        const V name = line.substr(0, colon), value = line.substr(colon + 1);
        if (name == "SourceURL") {
            if (!source.empty() || value.empty()) return {};
            source = value;
            continue;
        }
        size_t* offset = name == "StartHTML" ? &start : name == "EndHTML" ? &end :
                         name == "StartFragment" ? &first : name == "EndFragment" ? &last : nullptr;
        if (!offset) {
            if (name != "Version" && name != "StartSelection" && name != "EndSelection") return {};
            continue;
        }
        if (*offset != V::npos || value.empty()) return {};
        const auto result = std::from_chars(value.data(), value.data() + value.size(), *offset);
        if (result.ec != std::errc{} || result.ptr != value.data() + value.size() || *offset > raw.size()) return {};
    }
    if (pos != start || start >= end || end > raw.size() || first < start || first >= last || last > end ||
        raw.substr(0, end).find('\0') != V::npos) return {};
    const V html = raw.substr(start, end - start);
    if (source == expected) {
        auto page = Parse(html, url);
        page.image.clear();
        if (page) return page;
    }
    // A link copied from another page can carry its plain anchor label.
    // Require the entire fragment to be one exact, unambiguous anchor.
    const V fragment = Trim(raw.substr(first, last - first));
    if (!fragment.starts_with("<a href=\"") || !fragment.ends_with("</a>")) return {};
    const auto quote = fragment.find('"', 9);
    if (quote == V::npos || fragment.substr(9, quote - 9) != expected ||
        fragment.substr(quote, 2) != "\">" || quote + 2 >= fragment.size() - 4) return {};
    const auto text = fragment.substr(quote + 2, fragment.size() - quote - 6);
    if (text.find('<') != V::npos || text.find('>') != V::npos || Trim(text) == expected) return {};
    return {Plain(text, MaxTitle), {}, {}};
}
}
