#pragma once
#include "launch_icon_policy.h"
#include <algorithm>
#include <string>
#include <string_view>
#include <vector>

namespace cove::launch {
struct Link {
    std::wstring name, url;
    std::wstring icon{}; // empty=automatic local mark; i=initials; g=globe; p=normalized local image
    bool operator==(const Link&) const = default;
};
inline constexpr size_t kMaxLinks = 32, kMaxName = 48, kMaxUrl = 1024;
inline bool ValidName(std::wstring_view name) {
    return !name.empty() && name.size() <= kMaxName &&
           name.find_first_not_of(L" ") != std::wstring_view::npos &&
           std::none_of(name.begin(),name.end(),[](wchar_t c){return c < 32 || c == 127;});
}
// Restrict saved shortcuts to explicit HTTPS web URLs. No shell protocols,
// credentials, backslashes, quotes, control characters or whitespace.
inline bool ValidUrl(std::wstring_view url) {
    if (!url.starts_with(L"https://") || url.size() > kMaxUrl ||
        std::any_of(url.begin(),url.end(),[](wchar_t c){return c<=32 || c==127 || c==L'\\' || c==L'"' || c==L'<' || c==L'>'; })) return false;
    const auto rest=url.substr(8);
    const auto host=rest.substr(0,rest.find_first_of(L"/?#"));
    if(host.empty() || host.front()==L'.' || host.back()==L'.' || host.find(L'.')==std::wstring_view::npos) return false;
    return std::all_of(host.begin(),host.end(),[](wchar_t c){
        return (c>=L'a'&&c<=L'z') || (c>=L'A'&&c<=L'Z') || (c>=L'0'&&c<=L'9') || c==L'.' || c==L'-';
    }) && host.find(L"..")==std::wstring_view::npos;
}
inline std::wstring Host(std::wstring_view url) {
    if (!ValidUrl(url)) return {};
    const auto rest=url.substr(8);
    return std::wstring(rest.substr(0,rest.find_first_of(L"/?#")));
}
inline std::vector<Link> Defaults() {
    return {{L"ChatGPT",L"https://chatgpt.com/"},{L"Claude",L"https://claude.ai/"},
        {L"Gemini",L"https://gemini.google.com/"},{L"Perplexity",L"https://www.perplexity.ai/"},
        {L"Copilot",L"https://copilot.microsoft.com/"},{L"Grok",L"https://grok.com/"},
        {L"DeepSeek",L"https://chat.deepseek.com/"},{L"Meta AI",L"https://www.meta.ai/"},
        {L"Mistral",L"https://chat.mistral.ai/"},{L"Qwen",L"https://chat.qwen.ai/"},
        {L"Kimi",L"https://www.kimi.com/"},{L"NotebookLM",L"https://notebooklm.google.com/"},
        {L"Poe",L"https://poe.com/"},{L"HuggingChat",L"https://huggingface.co/chat/"}};
}
inline std::wstring Encode(const std::vector<Link>& links) {
    const bool custom=std::any_of(links.begin(),links.end(),[](const Link& l){return !l.icon.empty()&&ValidIconToken(l.icon);});
    std::wstring out=custom?L"v2\n":L"v1\n"; // empty list is different from never configured
    size_t count=0;
    for (const auto& link:links) {
        if (ValidName(link.name)&&ValidUrl(link.url)&&count<kMaxLinks) {
            out+=link.name+L"\t"+link.url;
            if(custom){out+=L'\t';if(ValidIconToken(link.icon))out+=link.icon;}
            out+=L'\n';++count;
        }
    }
    return out;
}
inline std::vector<Link> Decode(std::wstring_view raw) {
    if(raw.empty()) return Defaults();
    std::vector<Link> links;
    const bool custom=raw.starts_with(L"v2\n");
    if(!custom&&!raw.starts_with(L"v1\n"))return links;
    raw.remove_prefix(3);
    while(!raw.empty()&&links.size()<kMaxLinks) {
        const auto end=raw.find(L'\n');
        const auto line=raw.substr(0,end);
        const auto split=line.find(L'\t');
        if(split!=std::wstring_view::npos) {
            const auto rest=line.substr(split+1);
            const auto iconSplit=custom?rest.find(L'\t'):std::wstring_view::npos;
            Link link{std::wstring(line.substr(0,split)),std::wstring(rest.substr(0,iconSplit))};
            if(iconSplit!=std::wstring_view::npos){
                const auto token=rest.substr(iconSplit+1);
                if(ValidIconToken(token))link.icon=token; // malformed choices fall back without losing URL/name
            }
            if(ValidName(link.name)&&ValidUrl(link.url)) links.push_back(std::move(link));
        }
        if(end==std::wstring_view::npos) break;
        raw.remove_prefix(end+1);
    }
    return links;
}
}
