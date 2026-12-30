#pragma once
// Offline address-derived identity only. No clipboard owner inference, DNS,
// network, browser/favicons, HTML or addition to the persisted Shelf schema.
#include <algorithm>
#include <initializer_list>
#include <string>
#include <string_view>
#include <vector>

namespace sys::shelfmeta {
enum class ContentSite { Generic, X, YouTube, GitHub, Facebook, Instagram, Reddit, LinkedIn };
struct AddressOrigin {
    ContentSite site=ContentSite::Generic;
    std::wstring host, title, type; // all derived strictly from the supplied address
};
inline constexpr size_t kOriginUrlMax=2048;
inline bool OriginAlpha(wchar_t c){return (c>=L'a'&&c<=L'z')||(c>=L'A'&&c<=L'Z');}
inline bool OriginDigit(wchar_t c){return c>=L'0'&&c<=L'9';}
inline wchar_t OriginFold(wchar_t c){return c>=L'A'&&c<=L'Z'?static_cast<wchar_t>(c-L'A'+L'a'):c;}
inline std::wstring LowerOrigin(std::wstring_view v){std::wstring s(v);for(wchar_t& c:s)c=OriginFold(c);return s;}
inline bool OriginHost(std::wstring_view host){
    if(host.empty()||host.size()>253||host.back()==L'.'||host.find(L'.')==std::wstring_view::npos)return false;
    size_t p=0;
    while(p<host.size()){
        size_t e=host.find(L'.',p);if(e==std::wstring_view::npos)e=host.size();
        auto label=host.substr(p,e-p);
        if(label.empty()||label.size()>63||label.front()==L'-'||label.back()==L'-')return false;
        for(wchar_t c:label)if(!OriginAlpha(c)&&!OriginDigit(c)&&c!=L'-')return false;
        p=e+1;
    }
    return true;
}
inline bool OriginNumber(std::wstring_view s){
    return !s.empty()&&s.size()<=24&&std::all_of(s.begin(),s.end(),OriginDigit);
}
inline bool OriginName(std::wstring_view s,size_t max,bool dash,bool dot){
    if(s.empty()||s.size()>max||s==L"."||s==L"..")return false;
    for(wchar_t c:s)if(!OriginAlpha(c)&&!OriginDigit(c)&&c!=L'_'&&!(dash&&c==L'-')&&!(dot&&c==L'.'))return false;
    return true;
}
inline bool ReservedOrigin(std::wstring_view s, std::initializer_list<std::wstring_view> reserved){
    const auto low=LowerOrigin(s);
    return std::find(reserved.begin(),reserved.end(),std::wstring_view(low))!=reserved.end();
}
// Accept only the exact aliases shared by Shelf and saved HTTPS shortcuts.
inline ContentSite SiteForHost(std::wstring_view host) {
    if(ReservedOrigin(host,{L"x.com",L"www.x.com",L"twitter.com",L"www.twitter.com",L"mobile.twitter.com",L"m.twitter.com"}))return ContentSite::X;
    if(ReservedOrigin(host,{L"youtube.com",L"www.youtube.com",L"m.youtube.com",L"music.youtube.com",L"youtu.be",L"www.youtu.be"}))return ContentSite::YouTube;
    if(ReservedOrigin(host,{L"github.com",L"www.github.com",L"gist.github.com"}))return ContentSite::GitHub;
    if(ReservedOrigin(host,{L"facebook.com",L"www.facebook.com",L"m.facebook.com",L"fb.com",L"www.fb.com",L"fb.watch"}))return ContentSite::Facebook;
    if(ReservedOrigin(host,{L"instagram.com",L"www.instagram.com"}))return ContentSite::Instagram;
    if(ReservedOrigin(host,{L"reddit.com",L"www.reddit.com",L"old.reddit.com",L"redd.it"}))return ContentSite::Reddit;
    if(ReservedOrigin(host,{L"linkedin.com",L"www.linkedin.com",L"lnkd.in"}))return ContentSite::LinkedIn;
    return ContentSite::Generic;
}
inline AddressOrigin ReadAddressOrigin(std::wstring_view raw){
    AddressOrigin out;
    if(raw.size()>kOriginUrlMax)return out;
    size_t first=raw.find_first_not_of(L" \t\r\n"),last=raw.find_last_not_of(L" \t\r\n");
    if(first==std::wstring_view::npos)return out;
    raw=raw.substr(first,last-first+1);
    // Disallow controls, whitespace or ambiguous backslash anywhere; standard
    // query/fragment bytes are never consumed for title/type/badge derivation.
    for(wchar_t c:raw)if(c<=32||c==127||c==L'\\'||c==L'<'||c==L'>'||c==L'"'||c==L'\0')return out;
    const auto prefix=LowerOrigin(raw.substr(0,8));
    size_t begin=prefix.starts_with(L"https://")?8u:prefix.starts_with(L"http://")?7u:prefix.starts_with(L"www.")?0u:raw.size();
    if(begin>=raw.size())return out;
    size_t end=raw.find_first_of(L"/?#",begin);if(end==std::wstring_view::npos)end=raw.size();
    auto host=LowerOrigin(raw.substr(begin,end-begin));
    // Exact known aliases only; no suffix/prefix wildcard, no dot tricks,
    // userinfo, explicit port, IP, encoded host, Unicode lookalike.
    if(!OriginHost(host))return out;
    out.host=host;out.site=SiteForHost(host);
    const auto q=raw.find_first_of(L"?#",end);
    const auto path=raw.substr(end,(q==std::wstring_view::npos?raw.size():q)-end);
    std::vector<std::wstring_view> seg;
    for(size_t i=0;i<path.size();){
        if(path[i]==L'/'){++i;continue;}
        size_t e=path.find(L'/',i);if(e==std::wstring_view::npos)e=path.size();
        seg.push_back(path.substr(i,e-i));i=e;
        if(seg.size()>6)break; // only the small leading route shape is needed
    }
    // Ambiguous traversal/encoding never supplies an inferred identity.
    bool ambiguous=false;
    for(auto part:seg)if(part==L"."||part==L".."||part.find(L'%')!=std::wstring_view::npos){ambiguous=true;break;}
    if(ambiguous)seg.clear();
    if(out.site==ContentSite::X){
        out.type=L"X link";out.title=L"X / Twitter";
        if(seg.empty())return out;
        bool username=OriginName(seg[0],15,false,false)&&!ReservedOrigin(seg[0],{L"i",L"home",L"explore",L"search",L"notifications",L"messages",L"settings",L"login",L"signup",L"compose",L"intent",L"share",L"hashtag",L"tos",L"privacy",L"about",L"download"});
        if(seg.size()>=3&&seg[1]==L"status"&&OriginNumber(seg[2])){
            out.type=L"Post link";out.title=username?L"@"+std::wstring(seg[0]):L"Post on X";return out;
        }
        if(seg.size()==1&&username){out.type=L"Profile link";out.title=L"@"+std::wstring(seg[0]);}
        return out;
    }
    if(out.site==ContentSite::YouTube){
        out.type=L"YouTube link";out.title=L"YouTube";
        if(host==L"youtu.be"||host==L"www.youtu.be"){
            if(seg.size()==1&&OriginName(seg[0],16,true,false))out.type=L"Video link",out.title=L"YouTube video";
        }else if(!seg.empty()){
            if(seg[0]==L"watch"||seg[0]==L"shorts"||seg[0]==L"live"||seg[0]==L"embed")
                out.type=L"Video link",out.title=seg[0]==L"shorts"?L"YouTube Short":L"YouTube video";
            else if(seg[0]==L"playlist")out.type=L"Playlist link",out.title=L"YouTube playlist";
            else if(seg[0].starts_with(L"@")&&OriginName(seg[0].substr(1),32,true,true))
                out.type=L"Channel link",out.title=std::wstring(seg[0]);
        }
        return out;
    }
    if(out.site==ContentSite::GitHub){
        out.type=L"GitHub link";out.title=L"GitHub";
        if(host==L"gist.github.com"){out.type=L"Gist link";out.title=L"GitHub Gist";return out;}
        if(seg.size()<2||!OriginName(seg[0],39,true,false)||!OriginName(seg[1],100,true,true)||
           ReservedOrigin(seg[0],{L"settings",L"login",L"search",L"marketplace",L"explore",L"topics",L"orgs",L"users",L"notifications",L"features",L"about",L"account",L"security",L"apps",L"new",L"collections",L"events",L"sponsors",L"codespaces",L"copilot",L"pricing",L"site"}))return out;
        out.title=std::wstring(seg[0])+L"/"+std::wstring(seg[1]);out.type=L"Repository link";
        if(seg.size()>=3&&seg[2]==L"actions"){
            out.title+=L" / Actions";out.type=L"Actions link";
            if(seg.size()>=5&&seg[3]==L"runs"&&OriginNumber(seg[4]))out.title+=L" / "+std::wstring(seg[4]);
        }else if(seg.size()>=4&&seg[2]==L"pull"&&OriginNumber(seg[3])){
            out.title+=L" / PR "+std::wstring(seg[3]);out.type=L"Pull request link";
        }else if(seg.size()>=4&&seg[2]==L"issues"&&OriginNumber(seg[3])){
            out.title+=L" / Issue "+std::wstring(seg[3]);out.type=L"Issue link";
        }
        return out;
    }
    // Exact public website aliases only. A copied address identifies its
    // destination, never proves where the user originally copied it.
    if(out.site==ContentSite::Facebook){
        out.type=L"Facebook link";out.title=L"Facebook";
    }else if(out.site==ContentSite::Instagram){
        out.type=L"Instagram link";out.title=L"Instagram";
    }else if(out.site==ContentSite::Reddit){
        out.type=L"Reddit link";out.title=L"Reddit";
    }else if(out.site==ContentSite::LinkedIn){
        out.type=L"LinkedIn link";out.title=L"LinkedIn";
    }
    return out;
}
inline const wchar_t* ContentMark(ContentSite site){
    switch(site){
    case ContentSite::X:return L"X";
    case ContentSite::YouTube:return L"YT";
    case ContentSite::GitHub:return L"GH";
    case ContentSite::Facebook:return L"f";
    case ContentSite::Instagram:return L"IG";
    case ContentSite::Reddit:return L"R";
    case ContentSite::LinkedIn:return L"in";
    default:return L"";
    }
}
}
