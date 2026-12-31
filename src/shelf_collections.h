// Small, dependency-free rules shared by the shelf engine, UI and tests.
#pragma once
#include <algorithm>
#include <cstdint>
#include <cwctype>
#include <string>
#include <string_view>
#include <vector>

namespace sys {
struct ShelfCollection {
    uint32_t id=0; // nonzero; zero is the original, unfiled Shelf
    std::wstring name;
    bool pinned=false;
};
namespace shelfmeta {
constexpr size_t kCollectionsMax=32, kCollectionNameMax=40, kSourceMax=96;
constexpr uint32_t kAll=0xffffffffu, kIdMax=0x7ffffffeu;

inline std::wstring Clean(std::wstring s,size_t cap) {
    for(auto& ch:s)if(ch<32||ch==127)ch=L' ';
    auto from=s.find_first_not_of(L' '), to=s.find_last_not_of(L' ');
    return from==std::wstring::npos?std::wstring{}:s.substr(from,(std::min)(cap,to-from+1));
}
inline std::wstring Lower(std::wstring s) {
    for(auto& ch:s)ch=static_cast<wchar_t>(std::towlower(ch));
    return s;
}
inline std::wstring Source(std::wstring s) {
    const auto at=s.find_last_of(L"\\/");
    if(at!=std::wstring::npos)s.erase(0,at+1);
    s=Clean(s,kSourceMax);
    auto low=Lower(s);
    if(low.size()>4&&low.compare(low.size()-4,4,L".exe")==0)s.resize(s.size()-4);
    return s;
}
inline bool PrivateApp(const std::wstring& source) {
    const auto low=Lower(source);
    for(const wchar_t* name:{L"1password",L"bitwarden",L"keepass",L"lastpass",L"dashlane",L"keeperpasswordmanager",L"passwordsafe",L"nordpass",L"enpass",L"roboform"})
        if(low.find(name)!=std::wstring::npos)return true;
    return false;
}
inline bool LooksSensitive(const std::wstring& text) {
    // Deliberately conservative supplement to the originating application's
    // privacy flags. Not a password detector or a guarantee. Only auto-capture
    // is affected, never intentionally dropped/saved content.
    const auto low=Lower(text.substr(0,8192));
    // Private calendar feeds carry bearer URLs. Keep them out of automatic
    // Shelf history/metadata; a public Google calendar link is not secret.
    if ((low.find(L"calendar.google.com/calendar/ical/")!=std::wstring::npos&&low.find(L"/private-")!=std::wstring::npos)||
        (low.find(L"/owa/calendar/")!=std::wstring::npos&&low.find(L".ics")!=std::wstring::npos)||
        low.find(L"icloud.com/published/")!=std::wstring::npos)return true;
    for(const wchar_t* marker:{L"-----begin private key-----",L"-----begin rsa private key-----",L"-----begin ec private key-----",
                              L"-----begin openssh private key-----",L"ghp_",L"github_pat_",L"gho_",L"ghs_",L"xoxb-",L"xoxp-",L"sk-proj-",L"sk-ant-"})
        if(low.find(marker)!=std::wstring::npos)return true;
    for(const wchar_t* marker:{L"password=",L"password:",L"passwd=",L"passphrase=",L"api_key=",L"api-key:",L"client_secret=",L"authorization: bearer ",L"access_token="}){
        size_t at=low.find(marker);
        if(at==std::wstring::npos)continue;
        at+=std::char_traits<wchar_t>::length(marker);
        at=low.find_first_not_of(L" \t\r\n\"'",at);
        if(at!=std::wstring::npos&&low[at]!=L'<'&&low[at]!=L'$'&&low[at]!=L'{')return true;
    }
    const auto first=low.find_first_not_of(L" \t\r\n"),last=low.find_last_not_of(L" \t\r\n");
    // Unlabelled six-digit OTPs are not worth keeping automatically.
    return first!=std::wstring::npos&&last-first+1==6&&last+1<=low.size()&&
        std::all_of(low.begin()+first,low.begin()+last+1,[](wchar_t ch){return ch>=L'0'&&ch<=L'9';});
}
// Never interpret a malformed ID such as "1old" as a reference to collection 1.
inline uint32_t CollectionId(std::wstring_view value) {
    uint32_t id=0;
    for (wchar_t ch : value) {
        if (ch<L'0' || ch>L'9') return 0;
        const auto digit=static_cast<uint32_t>(ch-L'0');
        if (id>(kIdMax-digit)/10) return 0;
        id=id*10+digit;
    }
    return id;
}
inline uint32_t NextId(const std::vector<ShelfCollection>& cs) {
    if(cs.size()>=kCollectionsMax)return 0;
    for(uint32_t candidate=1;candidate<=kCollectionsMax+1;++candidate)
        if(std::none_of(cs.begin(),cs.end(),[&](const auto& c){return c.id==candidate;}))return candidate;
    return 0;
}
inline bool ValidName(const std::vector<ShelfCollection>& cs,const std::wstring& name,uint32_t except=0) {
    if(name.empty())return false;
    const auto wanted=Lower(name);
    if(wanted==L"all"||wanted==L"all collections"||wanted==L"unfiled")return false;
    return std::none_of(cs.begin(),cs.end(),[&](const auto& c){return c.id!=except&&Lower(c.name)==wanted;});
}
inline bool MatchesCollection(uint32_t item,uint32_t filter){return filter==kAll||item==filter;}
// The sender consumes its stored target before testing; missing or changed
// windows, focused fields or clipboard sequence always mean copy-only.
inline bool SafePaste(bool target,bool focused,bool foregroundMatches,bool focusMatches,bool sequenceMatches) {
    return target&&focused&&foregroundMatches&&focusMatches&&sequenceMatches;
}
}
}
