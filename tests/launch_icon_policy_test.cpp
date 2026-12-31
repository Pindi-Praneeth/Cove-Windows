#include "../src/launch_links.h"
#include "../src/launch_ai_marks.h"
#include <cassert>
#include <iostream>
using namespace cove::launch;
int main(){
    IconPixels pixels{};
    for(size_t i=0;i<pixels.size();i+=4){pixels[i]=12;pixels[i+1]=40;pixels[i+2]=80;pixels[i+3]=128;}
    const auto token=EncodeIcon(pixels);
    IconPixels decoded{};
    assert(token.size()==kIconChars&&CustomIconToken(token)&&DecodeIcon(token,decoded)&&decoded==pixels);
    auto invalid=token;invalid[2]=L'!';assert(!DecodeIcon(invalid,decoded));
    invalid=token;invalid[invalid.size()-3]=L'B';assert(!CustomIconToken(invalid));
    assert(EncodeIcon(IconPixels{}).empty());pixels[0]=255;assert(EncodeIcon(pixels).empty());
    auto old=Defaults();assert(Encode(old).starts_with(L"v1\n")&&Decode(Encode(old))==old);
    old[0].icon=L"g";old[1].icon=L"i";old[2].icon=token;
    std::swap(old[2],old[0]);assert(Encode(old).starts_with(L"v2\n")&&Decode(Encode(old))==old);
    assert(Decode(L"v2\nA\thttps://example.com/\tgarbage\n")==std::vector<Link>({{L"A",L"https://example.com/"}}));
    assert(Decode(L"v2\nA\tfile:///unsafe\tg\n").empty());
    assert(Decode(L"v1\nA\thttps://example.com/\n")[0].icon.empty());
    assert(LocalIconPath(L"C:\\Icons\\local.PNG")&&LocalIconPath(L"D:\\Custom.ICO"));
    for(const wchar_t* bad:{L"\\\\server\\file.png",L"\\\\?\\C:\\x.png",L"C:\\..\\file.png",L"C:\\x.png:alternate",L"C:\\x.exe",L"C:\\folder.\\x.png",L"C:\\folder\\\\x.png",L"C:\\folder /x.png"})
        assert(!LocalIconPath(bad));
    std::vector<uint8_t> png(33);
    const std::array<uint8_t,16> signature{137,80,78,71,13,10,26,10,0,0,0,13,'I','H','D','R'};
    std::copy(signature.begin(),signature.end(),png.begin());png[19]=16;png[23]=32;
    assert(InspectIconBytes(png)==IconFormat::Png);
    png[16]=1;assert(InspectIconBytes(png)==IconFormat::None);png[16]=0;
    std::vector<uint8_t> ico(22);ico[2]=1;ico[4]=1;ico[6]=16;ico[7]=32;ico[14]=33;ico[18]=22;
    ico.insert(ico.end(),png.begin(),png.end());assert(InspectIconBytes(ico)==IconFormat::Ico);
    ico[18]=255;assert(InspectIconBytes(ico)==IconFormat::None);ico[18]=22;ico[6]=17;assert(InspectIconBytes(ico)==IconFormat::None);
    ico.resize(kIconInputLimit+1);assert(InspectIconBytes(ico)==IconFormat::None);
    const auto* hf=BundledAiMark(L"HuggingFace.CO");assert(hf&&BundledAiMark(L"WWW.HUGGINGFACE.CO")==hf);
    assert(DecodeIcon(*hf,decoded));
    for(const auto& link:Defaults()){
        const auto* bundled=BundledAiMark(Host(link.url));
        assert((bundled!=nullptr)==(Host(link.url)!=L"chatgpt.com"));if(bundled){assert(DecodeIcon(*bundled,decoded));assert(!BundledAiMark(Host(link.url),L"i"));}
    }
    for(const auto* host:{L"huggingface.co.example.com",L"evil-huggingface.co",L"huggingface.co.evil",L"foo.huggingface.co",
        L"huggingface.co.",L"huggingface.co@evil.com",L"https://huggingface.co",L"huggingface.co:443",L"claude.ai.evil",L"foo.claude.ai",L"grok.com.evil",L"evil-meta.ai"})
        assert(!BundledAiMark(host));
    for(const auto* choice:{L"i",L"g",L"pbad"})assert(!BundledAiMark(L"huggingface.co",choice));
    assert(!BundledAiMark(L"huggingface.co",*hf));
    assert(OwnerAiNeedsPlate(L"GROK.COM")&&OwnerAiNeedsPlate(L"www.kimi.com"));
    assert(!OwnerAiNeedsPlate(L"grok.com",L"i")&&!OwnerAiNeedsPlate(L"grok.com.evil")&&!OwnerAiNeedsPlate(L"claude.ai"));
    std::cout<<"Launch icon v1/v2 migration, normalized pixels, bounded PNG/ICO and exact local brand eligibility passed\n";
}
