#pragma once
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace cove::launch {
inline constexpr unsigned kIconSide=32;
inline constexpr size_t kIconBytes=kIconSide*kIconSide*4u;
inline constexpr size_t kIconChars=1u+((kIconBytes+2u)/3u)*4u;
inline constexpr size_t kIconInputLimit=2u*1024u*1024u;
using IconPixels=std::array<uint8_t,kIconBytes>;
inline int Base64Digit(wchar_t c) {
    if(c>=L'A'&&c<=L'Z')return c-L'A';
    if(c>=L'a'&&c<=L'z')return c-L'a'+26;
    if(c>=L'0'&&c<=L'9')return c-L'0'+52;
    return c==L'+'?62:c==L'/'?63:-1;
}
inline bool CustomIconToken(std::wstring_view s) {
    // Fixed byte length has two '=' padding characters and four unused bits.
    if(s.size()!=kIconChars||s.front()!=L'p'||!s.ends_with(L"=="))return false;
    for(size_t i=1;i<s.size()-2;++i)if(Base64Digit(s[i])<0)return false;
    return (Base64Digit(s[s.size()-3])&15)==0;
}
inline bool ValidIconToken(std::wstring_view s) {
    return s.empty()||s==L"i"||s==L"g"||CustomIconToken(s);
}
inline bool ValidPixels(const IconPixels& pixels) {
    bool visible=false;
    for(size_t i=0;i<pixels.size();i+=4){
        const auto alpha=pixels[i+3];
        if(pixels[i]>alpha||pixels[i+1]>alpha||pixels[i+2]>alpha)return false;
        visible=visible||alpha!=0;
    }
    return visible;
}
inline std::wstring EncodeIcon(const IconPixels& pixels) {
    if(!ValidPixels(pixels))return {};
    constexpr wchar_t base[]=L"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::wstring out;out.reserve(kIconChars);out.push_back(L'p');
    for(size_t i=0;i<pixels.size();i+=3){
        const uint32_t a=pixels[i],b=i+1<pixels.size()?pixels[i+1]:0,c=i+2<pixels.size()?pixels[i+2]:0;
        const uint32_t v=(a<<16)|(b<<8)|c;
        out.push_back(base[(v>>18)&63u]);out.push_back(base[(v>>12)&63u]);
        out.push_back(i+1<pixels.size()?base[(v>>6)&63u]:L'=');
        out.push_back(i+2<pixels.size()?base[v&63u]:L'=');
    }
    return out;
}
inline bool DecodeIcon(std::wstring_view s,IconPixels& pixels) {
    if(!CustomIconToken(s))return false;
    size_t at=0;
    for(size_t i=1;i<s.size();i+=4){
        const uint32_t a=static_cast<uint32_t>(Base64Digit(s[i])),b=static_cast<uint32_t>(Base64Digit(s[i+1]));
        const uint32_t c=s[i+2]==L'='?0u:static_cast<uint32_t>(Base64Digit(s[i+2]));
        const uint32_t d=s[i+3]==L'='?0u:static_cast<uint32_t>(Base64Digit(s[i+3]));
        const uint32_t v=(a<<18)|(b<<12)|(c<<6)|d;
        pixels[at++]=static_cast<uint8_t>(v>>16);
        if(at<pixels.size())pixels[at++]=static_cast<uint8_t>(v>>8);
        if(at<pixels.size())pixels[at++]=static_cast<uint8_t>(v);
    }
    return ValidPixels(pixels);
}
// Accept only directly local, fully specified DOS-drive paths; reject alternate
// streams, network/extended paths, dot components and ambiguous trailing names.
inline bool LocalIconPath(std::wstring_view path) {
    if(path.size()<7||path.size()>4096||path[1]!=L':'||path[2]!=L'\\'||
       !((path[0]>=L'A'&&path[0]<=L'Z')||(path[0]>=L'a'&&path[0]<=L'z')))return false;
    size_t at=3;
    while(at<path.size()){
        const auto end=path.find(L'\\',at);
        const auto part=path.substr(at,end-at);
        if(part.empty()||part.back()==L'.'||part.back()==L' '||part.find_first_of(L"/:*?\"<>|")!=std::wstring_view::npos||
           std::any_of(part.begin(),part.end(),[](wchar_t c){return c<32||c==127;}))return false;
        if(end==std::wstring_view::npos)break;
        at=end+1;
    }
    auto ext=path.substr(path.size()-4);
    std::wstring folded(ext);
    for(auto& ch:folded)if(ch>=L'A'&&ch<=L'Z')ch+=L'a'-L'A';
    return folded==L".png"||folded==L".ico";
}
enum class IconFormat { None, Png, Ico };
inline uint32_t Little32(const uint8_t* p) {return uint32_t(p[0])|(uint32_t(p[1])<<8)|(uint32_t(p[2])<<16)|(uint32_t(p[3])<<24);}
inline uint32_t Big32(const uint8_t* p) {return uint32_t(p[3])|(uint32_t(p[2])<<8)|(uint32_t(p[1])<<16)|(uint32_t(p[0])<<24);}
inline bool PngHeader(const uint8_t* p,size_t n,uint32_t limit=512) {
    constexpr std::array<uint8_t,16> magic{137,80,78,71,13,10,26,10,0,0,0,13,'I','H','D','R'};
    if(n<33||!std::equal(magic.begin(),magic.end(),p))return false;
    const auto w=Big32(p+16),h=Big32(p+20);
    return w>0&&w<=limit&&h>0&&h<=limit;
}
inline IconFormat InspectIconBytes(const std::vector<uint8_t>& file) {
    if(file.size()>kIconInputLimit)return IconFormat::None;
    const auto* p=file.data();const auto n=file.size();
    if(PngHeader(p,n))return IconFormat::Png;
    if(n<22||p[0]||p[1]||p[2]!=1||p[3]||p[5])return IconFormat::None;
    const unsigned count=p[4];const size_t end=6u+16u*count;
    if(!count||count>16||end>n)return IconFormat::None;
    // Bound every ICO entry before the codec sees it. PNG entries must match
    // directory dimensions; conventional DIB entries have a 40+ byte header.
    for(unsigned i=0;i<count;++i){
        const auto* entry=p+6u+i*16u;
        const uint32_t w=entry[0]?entry[0]:256u,h=entry[1]?entry[1]:256u;
        const size_t len=Little32(entry+8),off=Little32(entry+12);
        if(off<end||off>n||len<4||len>n-off)return IconFormat::None;
        const auto* image=p+off;
        if(PngHeader(image,len,256)){
            if(Big32(image+16)!=w||Big32(image+20)!=h)return IconFormat::None;
        }else {
            if(len<40||Little32(image)<40||Little32(image)>124||Little32(image)>len||
               Little32(image+4)!=w||Little32(image+8)!=h*2u||image[12]!=1||image[13]||
               Little32(image+20)>len)return IconFormat::None;
            const unsigned bits=image[14]+256u*image[15];
            const uint32_t compression=Little32(image+16);
            if((bits!=1&&bits!=4&&bits!=8&&bits!=16&&bits!=24&&bits!=32)||
                (compression!=0&&compression!=3))return IconFormat::None;
        }
    }
    return IconFormat::Ico;
}
}
