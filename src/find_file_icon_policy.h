#pragma once
#include "find_result_visual.h"
#include <string>
#include <string_view>

namespace cove::find_art::file_type {
// Only common, known file types enter the cache. Never query a path or filename.
inline std::wstring Extension(std::wstring_view name,bool directory=false){
    if(directory||name.find_first_of(L"\\/")!=name.npos)return {};
    const auto dot=name.find_last_of(L'.');
    if(dot==name.npos||dot==0)return {};
    auto ext=name.substr(dot);
    if(ext.size()<2||ext.size()>12)return {};
    std::wstring key(ext);
    for(size_t i=1;i<key.size();++i){
        auto& c=key[i];c=find_visual::Lower(c);
        if(!((c>=L'a'&&c<=L'z')||(c>=L'0'&&c<=L'9')))return {};
    }
    using namespace find_visual;
    if(Equal(key,L".pdf")||OneOf(key,documents)||OneOf(key,images)||OneOf(key,codes)||
       OneOf(key,archives)||OneOf(key,audio)||OneOf(key,videos))return key;
    return {};
}
inline std::wstring_view Trim(std::wstring_view s){
    const auto first=s.find_first_not_of(L" \t");
    if(first==s.npos)return {};
    return s.substr(first,s.find_last_not_of(L" \t")-first+1);
}
struct IconSpec{std::wstring path;int index=0;};
inline IconSpec Parse(std::wstring_view text){
    if(text.size()>32760)return {};
    text=Trim(text);
    if(text.empty()||text.starts_with(L'@'))return {}; // indirect/shell resource reference, not a file
    std::wstring_view path,rest;
    if(text.front()==L'"'){
        const auto end=text.find(L'"',1);if(end==text.npos)return {};
        path=text.substr(1,end-1);rest=Trim(text.substr(end+1));
    }else{
        const auto comma=text.find_last_of(L',');
        path=Trim(text.substr(0,comma));if(comma!=text.npos)rest=text.substr(comma);
    }
    if(path.empty()||path.find(L'"')!=path.npos)return {};
    // One allowlisted leading environment token; reject %1 and all file placeholders.
    if(path.front()==L'%'){
        const auto end=path.find(L'%',1);
        if(end==path.npos)return {};
        const auto token=path.substr(0,end+1);
        if(!find_visual::Equal(token,L"%SystemRoot%")&&!find_visual::Equal(token,L"%windir%")&&
           !find_visual::Equal(token,L"%ProgramFiles%")&&!find_visual::Equal(token,L"%ProgramFiles(x86)%")&&
           !find_visual::Equal(token,L"%LOCALAPPDATA%"))return {};
        if(end+1>=path.size()||path[end+1]!=L'\\'||path.find(L'%',end+1)!=path.npos)return {};
    }else if(path.find(L'%')!=path.npos)return {};
    int index=0;
    if(!rest.empty()){
        if(rest.front()!=L',')return {};
        rest=Trim(rest.substr(1));
        if(rest.empty())return {};
        const bool neg=rest.front()==L'-';
        if(neg)rest.remove_prefix(1);
        if(rest.empty())return {};
        for(auto c:rest){
            if(c<L'0'||c>L'9'||index>6553)return {};
            index=index*10+(c-L'0');
            if(index>65535)return {};
        }
        if(neg)index=-index;
    }
    return {std::wstring(path),index};
}
}
