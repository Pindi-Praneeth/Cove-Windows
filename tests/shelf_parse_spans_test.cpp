#include "../src/shelf_parse_spans.h"
#include <cassert>
#include <chrono>
#include <iostream>
#include <random>
#include <vector>

using V = std::wstring_view;
static std::vector<std::wstring> OldFields(const std::wstring& s) {
    std::vector<std::wstring> f;
    for (size_t at = 0;;) {
        auto end = s.find(L'\t',at);
        f.push_back(s.substr(at,end == std::wstring::npos ? end : end-at));
        if(end == std::wstring::npos) return f;
        at=end+1;
    }
}
static std::wstring OldUnescape(const std::wstring& s) {
    std::wstring out; out.reserve(s.size());
    for(size_t i=0;i<s.size();++i) {
        if(s[i]!=L'\\'||i+1==s.size()) {out+=s[i];continue;}
        wchar_t e=s[++i];out+=e==L'n'?L'\n':e==L'r'?L'\r':e==L't'?L'\t':e;
    }
    return out;
}
int main() {
    std::mt19937 rng(14446);
    const std::wstring alphabet=L"abcXYZ\\nt\t\r\n\u03a9\u4e2d";
    for(size_t n=0;n<10000;++n){
        std::wstring text;
        const auto len=rng()%2048;
        for(size_t i=0;i<len;++i) text+=alphabet[rng()%alphabet.size()];
        auto old=OldFields(text); auto now=shelfparse::Split(text);
        assert(now.size()==(std::min)(old.size(),shelfparse::kRecordFields));
        for(size_t i=0;i<now.size();++i){assert(now[i]==old[i]);assert(shelfparse::Unescape(now[i])==OldUnescape(old[i]));}
        assert(shelfparse::Unescape(text)==OldUnescape(text));
        std::vector<V> views;
        shelfparse::Lines(text,[&](V line){views.push_back(line);});
        std::vector<std::wstring> legacy;
        for(size_t at=0;at<text.size();){auto end=text.find(L'\n',at);if(end==std::wstring::npos)end=text.size();legacy.push_back(text.substr(at,end-at));at=end+1;}
        assert(views.size()==legacy.size());for(size_t i=0;i<views.size();++i)assert(views[i]==legacy[i]);
    }
    std::wstring text=L"I\t0\t-\t1\t123\t000000\t\t"+std::wstring(2*1024*1024,L'x')+L"\t\tM\t42\tFirefox\tH";
    const auto fields=shelfparse::Split(text);assert(fields.size()==13&&fields[7].size()==2*1024*1024&&fields[12]==L"H");
    assert(fields[7].data()==text.data()+text.find(L'x'));
    // Same checksum across both paths; report allocation eliminated by views.
    volatile size_t sink=0;
    auto measure=[&](bool old) {
        auto start=std::chrono::steady_clock::now();size_t sum=0;
        for(unsigned i=0;i<100;++i){if(old){auto f=OldFields(text);sum+=f[7].size()+f[12].size();}else {auto f=shelfparse::Split(text);sum+=f[7].size()+f[12].size();}}
        sink=sum;
        return std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
    };
    const auto old=measure(true);const auto before=sink;const auto now=measure(false);assert(sink==before);
    std::cout<<"10000 random parity cases; large-field view identity passed. Synthetic field split 100x: old "<<old<<" ms, new "<<now<<" ms; avoided one "<<fields[7].size()*sizeof(wchar_t)<<"-byte field copy per split.\n";
}
