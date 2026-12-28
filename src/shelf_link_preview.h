// A deliberately conservative, platform-independent policy and HTML-head parser.
// No I/O, cookies, browser state, HTML rendering or persistent metadata.
#pragma once
#include <algorithm>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>
#include <map>

namespace sys::linkpreview {
using S=std::string; using V=std::string_view;
inline constexpr size_t MaxUrl=1024, MaxHead=256*1024, MaxTitle=256, MaxDescription=512;
inline constexpr unsigned MaxRedirects=2, DeadlineMs=3000;
inline bool Alpha(char c){return (c>='a'&&c<='z')||(c>='A'&&c<='Z');}
inline bool Digit(char c){return c>='0'&&c<='9';}
inline bool Space(char c){return c==' '||c=='\r'||c=='\n'||c=='\t'||c=='\f';}
inline S Lower(V s){S r(s);for(char& c:r)if(c>='A'&&c<='Z')c=char(c-'A'+'a');return r;}
inline V Trim(V x){while(!x.empty()&&Space(x.front()))x.remove_prefix(1);while(!x.empty()&&Space(x.back()))x.remove_suffix(1);return x;}
inline std::vector<V> Split(V s,char sep){std::vector<V> a;for(size_t i=0;i<=s.size();){size_t j=s.find(sep,i);if(j==V::npos)j=s.size();a.push_back(s.substr(i,j-i));if(j==s.size())break;i=j+1;}return a;}
inline bool PrivateLabel(V s){
    // DNS resolution must also establish public addresses at the pinned endpoint.
    // These lexical exclusions catch common private/auth names before any DNS.
    for(V x:{"local","localhost","internal","intranet","lan","home","corp","private","test","invalid","onion","arpa"})
        if(s==x)return true;
    return false;
}
inline bool SensitiveSegment(V s) {
    S k=Lower(s);
    if(k=="."||k==".."||k.size()>64)return true;
    for(V x:{"login","signin","sign-in","logout","oauth","authorize","auth","account","accounts","password","reset","invite","invitations","token","secret","private","settings","session","sso","checkout","billing","admin","dashboard"})
        if(k==x)return true;
    for(V x:{"token=","secret=","password=","access_token","apikey","api_key","ghp_","github_pat_"})
        if(k.find(x)!=S::npos)return true;
    return false;
}
struct Url {S host,path;explicit operator bool()const{return !host.empty();} S String()const{return "https://"+host+path;}};
inline Url Eligible(V raw){
    if(raw.size()<9||raw.size()>MaxUrl||Lower(raw.substr(0,8))!="https://")return {};
    for(unsigned char c:raw) if(c<=32||c>=127||c=='?'||c=='#'||c=='@'||c=='%'||c=='\\'||c=='<'||c=='>'||c=='"'||c=='\'') return {};
    V rest=raw.substr(8);size_t slash=rest.find('/');
    S host=Lower(rest.substr(0,slash));V path=slash==V::npos?V("/"):rest.substr(slash);
    if(host.size()>253||host.empty()||host.back()=='.')return {};
    auto labels=Split(host,'.');if(labels.size()<2)return {};
    // No numeric endpoints, ports, bracket literals, odd numeric host forms, local domains.
    if(labels.back().size()<2||!std::all_of(labels.back().begin(),labels.back().end(),Alpha))return {};
    for(V label:labels){
        if(label.empty()||label.size()>63||label.front()=='-'||label.back()=='-'||PrivateLabel(label))return {};
        for(char c:label)if(!Alpha(c)&&!Digit(c)&&c!='-')return {};
    }
    for(V part:Split(path,'/')){
        if(SensitiveSegment(part))return {};
        for(char c:part)if(!Alpha(c)&&!Digit(c)&&c!='-'&&c!='_'&&c!='.'&&c!='~')return {};
    }
    return {host,S(path)};
}
// Wide clipboard addresses are inspected exactly as captured. Never narrow
// Unicode code units lossily (that can transform an unsafe URL into an eligible
// one). A syntactically eligible URL is NOT proof of DNS/TLS safety.
inline bool EligibleClipboard(std::wstring_view input) {
    if (input.size()>MaxUrl) return false;
    S ascii; ascii.reserve(input.size());
    for (wchar_t c:input) {
        if (c<0x21 || c>0x7e) return false;
        ascii.push_back(static_cast<char>(c));
    }
    return static_cast<bool>(Eligible(ascii));
}
// Offline fallback shown by the actual card, not an enabled network action.
// Keep the wording independent of the address itself and never label any
// syntactically eligible host as verified/public.
inline const wchar_t* OfflineStatus(std::wstring_view input) {
    return EligibleClipboard(input)
        ? L"Website metadata is not yet available."
        : L"This address is not eligible for website preview.";
}
inline Url SameOrigin(const Url& from,V candidate){
    if(candidate.empty()||candidate.size()>MaxUrl)return {};
    Url to;
    if(candidate.front()=='/'&&!candidate.starts_with("//"))to=Eligible("https://"+from.host+S(candidate));
    else to=Eligible(candidate);
    return to&&to.host==from.host?to:Url{};
}
inline bool AppendRune(S& out,uint32_t n,size_t cap) {
    if(n==0||n>0x10ffff||(n>=0xd800&&n<=0xdfff)||n<32||n==127||(n>=0x80&&n<=0x9f)||(n>=0x202a&&n<=0x202e)||(n>=0x2066&&n<=0x2069)||(n>=0x200b&&n<=0x200f)||n==0xfeff)return false;
    char b[4];size_t k=0;
    if(n<128)b[k++]=char(n);
    else if(n<2048){b[k++]=char(0xc0|(n>>6));b[k++]=char(0x80|(n&63));}
    else if(n<65536){b[k++]=char(0xe0|(n>>12));b[k++]=char(0x80|((n>>6)&63));b[k++]=char(0x80|(n&63));}
    else {b[k++]=char(0xf0|(n>>18));b[k++]=char(0x80|((n>>12)&63));b[k++]=char(0x80|((n>>6)&63));b[k++]=char(0x80|(n&63));}
    if(out.size()+k>cap)return false;
    out.append(b,k);return true;
}
inline bool Entity(V in,uint32_t& n){
    if(in=="amp")n='&';else if(in=="lt")n='<';else if(in=="gt")n='>';else if(in=="quot")n='"';else if(in=="apos"||in=="#39")n='\'';else if(in=="nbsp")n=' ';
    else if(in.size()>1&&in[0]=='#'){
        size_t p=1;unsigned base=10;n=0;if(in[p]=='x'||in[p]=='X'){base=16;++p;}if(p==in.size())return false;
        for(;p<in.size();++p){char c=in[p];unsigned d=Digit(c)?unsigned(c-'0'):c>='a'&&c<='f'?unsigned(c-'a'+10):c>='A'&&c<='F'?unsigned(c-'A'+10):99;if(d>=base||n>(0x10ffff-d)/base)return false;n=n*base+d;}
    }else return false;
    return true;
}
inline S Plain(V in,size_t cap){
    S out;out.reserve(std::min(in.size(),cap));bool ws=false;
    for(size_t i=0;i<in.size()&&out.size()<cap;){
        unsigned char c=static_cast<unsigned char>(in[i]);uint32_t n=c;size_t used=1;
        if(c=='&'){size_t end=in.find(';',i+1);if(end!=V::npos&&end-i<=12&&Entity(in.substr(i+1,end-i-1),n))used=end-i+1;}
        else if(c>=128){unsigned count=c>=0xf0&&c<=0xf4?4:c>=0xe0&&c<=0xef?3:c>=0xc2&&c<=0xdf?2:0;if(!count||i+count>in.size()){++i;continue;}n=c&((1u<<(7-count))-1);bool valid=true;for(unsigned j=1;j<count;++j){unsigned char d=static_cast<unsigned char>(in[i+j]);if((d&0xc0)!=0x80){valid=false;break;}n=(n<<6)|(d&63);}if(!valid||(count==2&&n<128)||(count==3&&n<2048)||(count==4&&n<65536)){++i;continue;}used=count;}
        i+=used;
        if(n==32||n==9||n==10||n==13||n==160){ws=!out.empty();continue;}
        if(ws){if(out.size()+1>=cap)break;out.push_back(' ');ws=false;}
        (void)AppendRune(out,n,cap);
    }
    while(!out.empty()&&out.back()==' ')out.pop_back();
    return out;
}
struct Metadata {S title,description,image;explicit operator bool()const{return !title.empty()||!description.empty();}};
inline size_t TagEnd(V x,size_t start){
    char quote=0;for(size_t i=start;i<x.size();++i){char c=x[i];if(quote){if(c==quote)quote=0;}else if(c=='\''||c=='"')quote=c;else if(c=='>')return i;}return V::npos;
}
inline std::map<S,S> Attributes(V raw){
    std::map<S,S> out;size_t i=0;
    while(i<raw.size()&&out.size()<32){
        while(i<raw.size()&&(Space(raw[i])||raw[i]=='/'))++i;
        size_t a=i;while(i<raw.size()&&!Space(raw[i])&&raw[i]!='='&&raw[i]!='/'&&raw[i]!='>')++i;
        if(i==a){++i;continue;}S key=Lower(raw.substr(a,i-a));
        while(i<raw.size()&&Space(raw[i]))++i;
        if(i>=raw.size()||raw[i]!='=')continue;
        ++i;while(i<raw.size()&&Space(raw[i]))++i;if(i>=raw.size())break;
        char quote=raw[i]=='\''||raw[i]=='"'?raw[i++]:0;a=i;
        while(i<raw.size()&&(quote?raw[i]!=quote:!Space(raw[i])&&raw[i]!='>'))++i;
        if(quote&&i==raw.size())break;
        if(key.size()<=32&&i-a<=MaxUrl&&(!out.count(key)))out.emplace(key,S(raw.substr(a,i-a)));
        if(quote)++i;
    }return out;
}
inline Metadata Parse(V bytes,const Url& url) {
    if(!url||bytes.size()>MaxHead)return {};
    S lower=Lower(bytes),title,ogTitle,desc,ogDesc,image;
    // Only the head, never JS or rendered DOM. Discard a body-only document.
    size_t head=S::npos;
    for(size_t cursor=0;cursor<lower.size();){
        size_t lt=lower.find('<',cursor);if(lt==S::npos)break;
        if(lower.compare(lt,4,"<!--")==0){auto end=lower.find("-->",lt+4);if(end==S::npos)return {};cursor=end+3;continue;}
        auto end=TagEnd(bytes,lt+1);if(end==V::npos)return {};
        if(lower.compare(lt,5,"<head")==0&&lt+5<lower.size()&&(Space(lower[lt+5])||lower[lt+5]=='>')){head=lt;break;}
        // Restrict the prelude: only declaration, processing instruction or html
        // element before the head. Reject script/body/invalid fake head.
        if(lower.compare(lt,2,"<!")&&lower.compare(lt,2,"<?")&&!(lower.compare(lt,5,"<html")==0&&lt+5<lower.size()&&(Space(lower[lt+5])||lower[lt+5]=='>')))return {};
        cursor=end+1;
    }
    if(head==S::npos)return {};
    size_t endHead=lower.size();
    size_t i=TagEnd(bytes,head+5);if(i==V::npos)return {};++i;
    while(i<endHead){
        size_t lt=lower.find('<',i);if(lt==S::npos||lt>=endHead)break;
        if(lower.compare(lt,4,"<!--")==0){auto end=lower.find("-->",lt+4);if(end==S::npos)break;i=end+3;continue;}
        size_t p=lt+1;while(p<endHead&&Space(lower[p]))++p;
        if(lower.compare(p,5,"/head")==0&&p+5<endHead&&(Space(lower[p+5])||lower[p+5]=='>'))break;
        size_t start=p;while(p<endHead&&Alpha(lower[p]))++p;
        V tag=V(lower).substr(start,p-start);
        size_t end=TagEnd(bytes,p);if(end==V::npos||end>=endHead)break;
        if(p<endHead&&!Space(lower[p])&&lower[p]!='>'&&lower[p]!='/'){i=end+1;continue;}
        if(tag=="body")break;
        if(tag=="script"||tag=="style"||tag=="template"||tag=="noscript"||tag=="iframe") {
            auto close=lower.find("</"+S(tag),end+1);if(close==S::npos||close>=endHead)break;auto ce=TagEnd(bytes,close);if(ce==V::npos)break;i=ce+1;continue;
        }
        if(tag=="title"){
            auto close=lower.find("</title",end+1);if(close==S::npos||close>=endHead)break;
            V value=bytes.substr(end+1,close-end-1);
            if(title.empty()&&value.find('<')==V::npos)title=Plain(value,MaxTitle);
            auto ce=TagEnd(bytes,close);if(ce==V::npos)break;i=ce+1;continue;
        }
        if(tag=="meta"){
            auto a=Attributes(bytes.substr(p,end-p)); S key=Lower(a.count("property")?a["property"]:a["name"]); V content=a["content"];
            if(key=="og:title"&&ogTitle.empty())ogTitle=Plain(content,MaxTitle);
            else if(key=="og:description"&&ogDesc.empty())ogDesc=Plain(content,MaxDescription);
            else if(key=="description"&&desc.empty())desc=Plain(content,MaxDescription);
            else if((key=="og:image"||key=="og:image:secure_url")&&image.empty()){
                Url u=SameOrigin(url,Plain(content,MaxUrl));if(u)image=u.String();
            }
        }
        i=end+1;
    }
    Metadata m{ogTitle.empty()?title:ogTitle,ogDesc.empty()?desc:ogDesc,image};
    if(!m)return {};
    return m;
}
// Fake-transport seam. A Windows adapter must verify the connected public IP
// before issuing each GET; cannot merely pre-resolve a hostname then reconnect.
struct Reply {unsigned status=0;bool publicTlsEndpoint=false;bool auth=false;S type,location,body;};
template<class Transport,class Cancel,class Clock>
Metadata FetchExplicit(V input,Transport request,Cancel cancelled,Clock now) {
    Url url=Eligible(input);
    const auto start=now();
    for(unsigned n=0;url&&n<=MaxRedirects&&!cancelled();++n) {
        auto elapsed=now()-start;if(elapsed>=DeadlineMs)return {};
        Reply r=request(url,MaxHead,DeadlineMs-static_cast<unsigned>(elapsed));
        if(cancelled()||now()-start>=DeadlineMs||!r.publicTlsEndpoint||r.auth)return {};
        if(r.status==301||r.status==302||r.status==303||r.status==307||r.status==308){url=SameOrigin(url,r.location);continue;}
        V content=Trim(r.type);auto sem=content.find(';');if(sem!=V::npos)content=Trim(content.substr(0,sem));
        if(r.status!=200||Lower(content)!="text/html"||r.body.size()>MaxHead)return {};
        return Parse(r.body,url);
    }return {};
}
}
