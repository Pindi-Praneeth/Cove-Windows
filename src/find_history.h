#pragma once
#include "indexed_find_policy.h"
#include <algorithm>
#include <limits>
#include <string>
#include <vector>

namespace cove::find_history {
inline constexpr int kFirstId=30000,kBrowse=29000,kThemes=29001,kClear=29002;
inline constexpr size_t kLimit=8;
enum class Source {Command,App,Website,Setting,File};
inline bool Safe(std::wstring_view q){
    // Conservative on purpose: no filenames, paths, URLs, digits, punctuation
    // beyond hyphens, non-ASCII names, long opaque words or secret-like text.
    if(q.size()<2||q.size()>40)return false;
    size_t word=0,words=1;
    for(const auto c:q){
        if((c>=L'a'&&c<=L'z')||(c>=L'A'&&c<=L'Z')){if(++word>20)return false;}
        else if(c==L' '||c==L'-'){word=0;if(++words>6)return false;}
        else return false;
    }
    const auto folded=indexed::Fold(q);
    for(auto deny:{L"password",L"passcode",L"secret",L"token",L"credential",L"apikey",L"api key",L"otp",L"ssn",L"social security",L"bank",L"credit",L"medical",L"private",L"login",L"auth",L"recovery",L"pin code",L"account",L"wallet",L"note ",L"task ",L"calc ",L"key ",L" key",L"passphrase",L"personal",L"confidential",L"access code"})
        if(folded.find(deny)!=folded.npos)return false;
    return true;
}
inline std::wstring Query(std::wstring_view raw,std::wstring_view label,Source source){
    if(source==Source::File)return {};
    const auto mode=indexed::SearchMode(raw);
    if(mode!=indexed::Mode::Default&&
       !(mode==indexed::Mode::Apps&&source==Source::App)&&
       !(mode==indexed::Mode::Settings&&source==Source::Setting))return {};
    auto plain=indexed::Trim(indexed::Query(raw));
    const auto folded=indexed::Fold(plain),name=indexed::Fold(label);
    // Never retain arbitrary typed text or a mere description/weak match.
    const bool settingsAlias=source==Source::Command&&name==L"cove settings"&&(folded==L"s"||folded==L"settings");
    if(settingsAlias)plain=L"Settings";
    else if(source==Source::Command&&name==L"wi-fi"&&folded==L"wifi")plain=L"Wi-Fi";
    else if((folded.size()<3&&name!=folded)||!name.starts_with(folded))return {};
    if(!Safe(plain)||!Safe(label))return {};
    if(folded==L"all commands"||folded==L"theme"||folded==L"themes")return {};
    if(mode==indexed::Mode::Apps)return L"app "+plain;
    if(mode==indexed::Mode::Settings)return L"settings "+plain;
    return plain;
}
struct Entry {int id;std::wstring query;};
class History {
public:
    const std::vector<Entry>& Entries()const{return entries;}
    const Entry* Find(int id)const{
        const auto it=std::find_if(entries.begin(),entries.end(),[&](const auto& e){return e.id==id;});
        return it==entries.end()?nullptr:&*it;
    }
    void Clear(){entries.clear();}
    bool Record(std::wstring_view raw,std::wstring_view label,Source source){
        auto q=Query(raw,label,source);
        if(q.empty())return false;
        const auto folded=indexed::Fold(q);
        auto it=std::find_if(entries.begin(),entries.end(),[&](const auto& e){return indexed::Fold(e.query)==folded;});
        if(it!=entries.end()){
            auto entry=std::move(*it);entries.erase(it);entries.insert(entries.begin(),std::move(entry));return true;
        }
        if(next==(std::numeric_limits<int>::max)()-800)return false;
        entries.insert(entries.begin(),{next++,std::move(q)});
        if(entries.size()>kLimit)entries.pop_back();
        return true;
    }
private:
    // Deliberately only in memory. Stable IDs are not reused after Clear.
    std::vector<Entry> entries;
    int next=kFirstId;
};
}
