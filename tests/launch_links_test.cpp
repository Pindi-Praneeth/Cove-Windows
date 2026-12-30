#include "../src/launch_links.h"
#include <cassert>
#include <iostream>

int main() {
    using namespace cove::launch;
    const auto original=Defaults();
    assert(original.size()==14);
    for(const auto& link:original){assert(ValidName(link.name));assert(ValidUrl(link.url));assert(!Host(link.url).empty());}
    assert(Decode(L"")==original);
    assert(Decode(Encode(original))==original);
    assert(Decode(Encode({})).empty());
    assert(Decode(L"unknown").empty());
    auto changed=original;
    changed.erase(changed.begin());
    changed.push_back({L"GitHub",L"https://github.com/Pindi-Praneeth"});
    std::swap(changed.front(),changed.back());
    assert(Decode(Encode(changed))==changed);
    for(std::wstring_view bad:{L"",L"http://example.com",L"file:///C:/Windows",L"javascript:alert(1)",
          L"ms-settings:",L"https://",L"https://example.com@evil.com",L"https://example.com\\bad",L"https://example.com\n",
          L"https://a..b/",L"https://.example.com",L"https://example.com/ x",L"https://example.com/\"cmd\""})
        assert(!ValidUrl(bad));
    assert(ValidUrl(L"https://example.com/path?x=1&y=2#ok"));
    assert(!ValidName(L"\tno")&&!ValidName(L"   "));
    assert(Decode(L"v1\nBad\tfile:///bad\nGood\thttps://example.com/\n").size()==1);
    std::vector<Link> large(kMaxLinks+3,{L"Good",L"https://example.com/"});
    assert(Decode(Encode(large)).size()==kMaxLinks);
    std::cout<<"Launcher defaults, custom ordering, persistence, empty list, size limits and HTTPS safety passed\n";
}
