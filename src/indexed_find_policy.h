#pragma once
#include <string>
#include <string_view>
#include <cwctype>
#include <cstdint>
#include <vector>

namespace cove::indexed {
constexpr int kMaxResults=24;
constexpr int kFirstId=10000;
constexpr unsigned kDebounceMs=80;
constexpr unsigned kCacheEntries=6, kCacheSeconds=20;

// The query is a local filename pattern, never a URL, SQL/AQS expression,
// remote scope, or command. "file " explicitly escapes command/calculator syntax.
inline std::wstring Trim(std::wstring s) {
    auto first=s.find_first_not_of(L" \t");
    if(first==s.npos)return {};
    return s.substr(first,s.find_last_not_of(L" \t")-first+1);
}
inline bool Prefix(std::wstring_view s,std::wstring_view prefix) {
    if(s.size()<prefix.size()+1||(s[prefix.size()]!=L' '&&s[prefix.size()]!=L'\t'))return false;
    for(size_t i=0;i<prefix.size();++i)if(towlower(s[i])!=static_cast<wint_t>(prefix[i]))return false;
    return true;
}

enum class Mode {Default,Files,Literal,Apps,Settings,Recent};
inline Mode SearchMode(std::wstring_view s){
    const auto first=s.find_first_not_of(L" \t");
    if(first==s.npos)return Mode::Default;
    s.remove_prefix(first);
    // Only a space-delimited filter. R:\... must never opt into Recent.
    if(Prefix(s,L"a:"))return Mode::Apps;
    if(Prefix(s,L"s:"))return Mode::Settings;
    if(Prefix(s,L"f:"))return Mode::Files;
    if(Prefix(s,L"r:"))return Mode::Recent;
    if(Prefix(s,L"file"))return Mode::Files;
    if(Prefix(s,L"contains"))return Mode::Literal;
    if(Prefix(s,L"app"))return Mode::Apps;
    if(Prefix(s,L"settings"))return Mode::Settings;
    if(Prefix(s,L"recent"))return Mode::Recent;
    return Mode::Default;
}
inline size_t FilePrefixLength(std::wstring_view s){
    const auto first=s.find_first_not_of(L" \t");
    if(first==s.npos)return 0;
    const auto mode=SearchMode(s);
    if(mode!=Mode::Default&&s[first+1]==L':')return first+3;
    switch(mode){
    case Mode::Files:return first+5;
    case Mode::Literal:return first+9;
    case Mode::Apps:return first+4;
    case Mode::Settings:return first+9;
    case Mode::Recent:return first+7;
    default:return 0;
    }
}
inline bool ExplicitFile(std::wstring_view s){return SearchMode(s)!=Mode::Default;} // explicit source: no Cove command interpretation
inline bool LiteralMode(std::wstring_view s){return SearchMode(s)==Mode::Literal;}
inline std::wstring_view QueryView(std::wstring_view s) {
    s.remove_prefix(FilePrefixLength(s));
    const auto first=s.find_first_not_of(L" \t");
    if(first==s.npos)return {};
    s=s.substr(first,s.find_last_not_of(L" \t")-first+1);
    if(s.size()>1&&s.front()==L'"'&&s.back()==L'"')s=s.substr(1,s.size()-2);
    return s;
}
inline std::wstring Query(std::wstring_view s){return std::wstring(QueryView(s));}
inline constexpr unsigned DebounceMs(Mode mode,bool direct,bool catalogsReady){
    // Only an explicit, fully resident app search is free of shell/index I/O.
    return direct||mode==Mode::Settings||(mode==Mode::Apps&&catalogsReady)?0u:kDebounceMs;
}
inline bool LocalPath(std::wstring_view p) {
    if(p.size()<3||p.size()>32760||!((p[0]>=L'A'&&p[0]<=L'Z')||(p[0]>=L'a'&&p[0]<=L'z'))||p[1]!=L':'||p[2]!=L'\\')return false;
    for(size_t i=3;i<p.size();++i) {
        const wchar_t c=p[i];
        if(c<32||(c>=127&&c<=159)||c==L':'||c==L'?'||c==L'*'||c==L'"'||c==L'<'||c==L'>'||c==L'|'||c==L'/')return false;
    }
    // Refuse dot traversal, alternate device spelling and ambiguous trailing characters.
    size_t start=3;
    while(start<p.size()){
        auto end=p.find(L'\\',start);
        if(end==p.npos)end=p.size();
        auto part=p.substr(start,end-start);
        if(part.empty()||part.back()==L'.'||part.back()==L' ')return false;
        start=end+1;
    }
    return true;
}
inline bool Eligible(std::wstring_view q){
    if(LocalPath(q))return true;
    if(q.size()<3||q.size()>120)return false;
    int word=0;
    for(auto c:q){
        if(c<32||(c>=127&&c<=159)||c==L'\\'||c==L'/'||c==L':'||c==L'"')return false;
        if(iswalnum(c)||c>=128)++word;
    }
    return word>=2;
}
inline std::wstring EscapeLike(std::wstring_view query){
    std::wstring safe;
    for(wchar_t c:query){
        if(c==L'\'')safe+=L"''";
        else if(c==L'%'||c==L'_'||c==L'['||c==L']')safe+=std::wstring{L'[',c,L']'};
        else safe+=c;
    }
    return safe;
}
inline bool TokenChar(wchar_t c){
    if(c<128)return (c>=L'A'&&c<=L'Z')||(c>=L'a'&&c<=L'z')||(c>=L'0'&&c<=L'9');
    // Windows handles language-specific word breaking. Treat common Unicode
    // separators and punctuation as delimiters; never interpolate ASCII syntax.
    return c>159&&c!=0x00a0&&!(c>=0x2000&&c<=0x206f)&&!(c>=0x3000&&c<=0x303f)&&
        !(c>=0xff00&&c<=0xff0f)&&!(c>=0xff1a&&c<=0xff20)&&!(c>=0xff3b&&c<=0xff40)&&!(c>=0xff5b&&c<=0xff65);
}
inline std::vector<std::wstring> FilenameTokens(std::wstring_view query){
    constexpr size_t maxTerms=8;
    std::vector<std::wstring> tokens;
    std::wstring token;
    auto commit=[&]{
        if(token.empty())return true;
        if(tokens.size()>=maxTerms)return false;
        tokens.push_back(std::move(token));token.clear();return true;
    };
    for(auto c:query){
        if(TokenChar(c))token+=c;
        else if(!commit())return {};
    }
    if(!commit())return {};
    return tokens;
}
inline std::wstring Sql(std::wstring_view query,bool literal=false) {
    if(!Eligible(query)||LocalPath(query))return {};
    const std::wstring select=L"SELECT TOP 64 System.ItemUrl, System.FileName FROM SYSTEMINDEX WHERE SCOPE='file:' AND ";
    // Only the explicitly requested substring mode uses a slower property scan.
    if(literal)return select+L"System.FileName LIKE '%"+EscapeLike(query)+L"%'";
    const auto terms=FilenameTokens(query);
    if(terms.empty())return {};
    std::wstring predicate=L"CONTAINS(System.FileName, '";
    for(size_t i=0;i<terms.size();++i){
        if(i)predicate+=L" AND ";
        predicate+=L"\""+terms[i]+L"*\"";
    }
    return select+predicate+L"')";
}

inline std::wstring Fold(std::wstring_view text){
    std::wstring result(text);
    for(auto& c:result)c=static_cast<wchar_t>(towlower(c));
    return result;
}
// Prepare the bounded query once per catalog. Scan words in place, including
// long display names. The eight-term SQL limit belongs to the query only.
struct NameQuery {
    std::wstring folded;
    std::vector<std::wstring> terms;
    explicit NameQuery(std::wstring_view q):folded(Fold(q)),terms(FilenameTokens(folded)){}
    bool MatchesFolded(std::wstring_view name) const {
        if(terms.empty())return false;
        unsigned missing=(1u<<terms.size())-1;
        for(size_t i=0;i<name.size();){
            if(!TokenChar(name[i])){++i;continue;}
            const auto start=i++;
            while(i<name.size()&&TokenChar(name[i]))++i;
            const auto word=name.substr(start,i-start);
            for(size_t j=0;j<terms.size();++j)
                if((missing&(1u<<j))&&word.starts_with(terms[j]))missing&=~(1u<<j);
            if(!missing)return true;
        }
        return false;
    }
    int RankFolded(std::wstring_view name) const {
        if(name==folded)return 0;
        const auto dot=name.find_last_of(L'.');
        if(dot!=name.npos&&name.substr(0,dot)==folded)return 0;
        if(name.starts_with(folded))return 1;
        return MatchesFolded(name)?2:3;
    }
};
inline bool TokenMatch(std::wstring_view query,std::wstring_view name){
    return NameQuery(query).MatchesFolded(Fold(name));
}
inline int NameRank(std::wstring_view query,std::wstring_view name){
    return NameQuery(query).RankFolded(Fold(name));
}
struct SettingLink{const wchar_t* name;const wchar_t* uri;const wchar_t* words;};
// Documented Windows Settings URI pages. Never execute raw user-entered URIs.
inline constexpr SettingLink SettingsLinks[]={
    {L"Windows Settings",L"ms-settings:",L"system preferences"},
    {L"Display",L"ms-settings:display",L"monitor brightness resolution scaling"},
    {L"Sound",L"ms-settings:sound",L"audio speakers volume microphone"},
    {L"Bluetooth & devices",L"ms-settings:bluetooth",L"pair wireless headphones"},
    {L"Wi-Fi",L"ms-settings:network-wifi",L"wifi wireless internet network"},
    {L"Network & internet",L"ms-settings:network",L"ethernet vpn connectivity"},
    {L"Notifications",L"ms-settings:notifications",L"alerts do not disturb"},
    {L"Power & battery",L"ms-settings:powersleep",L"power sleep battery energy"},
    {L"Storage",L"ms-settings:storagesense",L"disk space drives files"},
    {L"Installed apps",L"ms-settings:appsfeatures",L"applications uninstall"},
    {L"Default apps",L"ms-settings:defaultapps",L"browser file associations"},
    {L"Startup apps",L"ms-settings:startupapps",L"login startup"},
    {L"Personalization",L"ms-settings:personalization",L"theme appearance"},
    {L"Background",L"ms-settings:personalization-background",L"wallpaper desktop"},
    {L"Colors",L"ms-settings:colors",L"dark light theme"},
    {L"Taskbar",L"ms-settings:taskbar",L"taskbar tray"},
    {L"Clipboard",L"ms-settings:clipboard",L"copy paste history"},
    {L"Time & language",L"ms-settings:dateandtime",L"clock timezone date"},
    {L"Language & region",L"ms-settings:regionlanguage",L"keyboard language input"},
    {L"Accessibility",L"ms-settings:easeofaccess",L"display contrast speech"},
    {L"Privacy & security",L"ms-settings:privacy",L"permissions camera microphone"},
    {L"Windows Update",L"ms-settings:windowsupdate",L"updates system patches"},
    {L"Accounts",L"ms-settings:accounts",L"user profile sign in"}
};
inline bool ValidSettingUri(std::wstring_view uri){
    for(const auto& item:SettingsLinks)if(uri==item.uri)return true;
    return false;
}
inline constexpr std::wstring_view kAppsFolderIdentity=L"::{4234d49b-0245-4df3-b780-3893943456e1}\\";
inline bool RelativeAppId(std::wstring_view id){
    if(id.empty()||id.size()>512)return false;
    for(auto c:id)if(!((c>=L'A'&&c<=L'Z')||(c>=L'a'&&c<=L'z')||(c>=L'0'&&c<=L'9')||
        c==L'.'||c==L'_'||c==L'-'||c==L'!'||c==L'{'||c==L'}'))return false;
    return true;
}
inline bool AppFolderIdentity(std::wstring_view identity){
    const auto folded=Fold(identity);
    return folded.starts_with(kAppsFolderIdentity)&&RelativeAppId(identity.substr(kAppsFolderIdentity.size()));
}
inline std::wstring CanonicalAppIdentity(std::wstring_view id){
    if(AppFolderIdentity(id))return std::wstring(id);
    if(!RelativeAppId(id))return {};
    return std::wstring(kAppsFolderIdentity)+std::wstring(id);
}
inline bool SameGeneration(uint64_t requested,uint64_t completed){return requested==completed;}
}
