#pragma once
#include <algorithm>
#include <cwctype>
#include <string>
#include <string_view>

namespace cove {
// Offsets into a single UTF-16 line. Keeping the end as the initial position
// also covers commands that prefill Find before its first frame.
struct FindEdit {
    size_t anchor=std::wstring::npos, caret=std::wstring::npos;
    float offset=0;
    wchar_t pending=0;
    double blinkAt=-1; // presentation only; movement/editing restarts visibility

    static bool High(wchar_t ch) { return ch>=0xd800 && ch<=0xdbff; }
    static bool Low(wchar_t ch) { return ch>=0xdc00 && ch<=0xdfff; }
    static size_t Boundary(std::wstring_view text,size_t i) {
        i=(std::min)(text.size(),i);
        if(i && i<text.size() && Low(text[i]) && High(text[i-1]))--i;
        return i;
    }
    void Clamp(std::wstring_view text) {
        const auto a=Boundary(text,anchor),c=Boundary(text,caret);
        if(a!=anchor||c!=caret)blinkAt=-1;
        anchor=a;caret=c;
    }
    size_t Start() const { return (std::min)(caret,anchor); }
    size_t Length() const { return (std::max)(caret,anchor)-Start(); }
    void Set(std::wstring_view text,size_t at,bool extend=false) {
        anchor=extend?Boundary(text,anchor):Boundary(text,at);
        caret=Boundary(text,at);pending=0;blinkAt=-1;
    }
    void All(std::wstring_view text) { anchor=0;caret=text.size();pending=0;blinkAt=-1; }
    size_t Step(std::wstring_view text,bool right,bool word) const {
        size_t i=Boundary(text,caret);
        if(right){
            if(word){
                while(i<text.size()&&!std::iswspace(text[i]))++i;
                while(i<text.size()&&std::iswspace(text[i]))++i;
            }else if(i<text.size()){
                ++i;
                if(i<text.size()&&Low(text[i])&&High(text[i-1]))++i;
            }
        }else if(word){
            while(i&&std::iswspace(text[i-1]))--i;
            while(i&&!std::iswspace(text[i-1]))--i;
        }else if(i)--i;
        return Boundary(text,i);
    }
    void Move(std::wstring_view text,bool right,bool extend,bool word) {
        Clamp(text);
        const size_t at=!extend&&Length() ? Start()+(right?Length():0) : Step(text,right,word);
        Set(text,at,extend);
    }
    bool Erase(std::wstring& text,bool forward,bool word=false) {
        Clamp(text);pending=0;
        if(!Length())anchor=Step(text,forward,word);
        if(!Length())return false;
        text.erase(Start(),Length());caret=anchor=Start();blinkAt=-1;
        return true;
    }
    bool Insert(std::wstring& text,std::wstring_view input,size_t limit) {
        Clamp(text);pending=0;
        const size_t retained=text.size()-Length();
        const size_t room=limit-(std::min)(limit,retained);
        const size_t n=Boundary(input,room);
        if(!n)return false;
        const size_t start=Start();
        const bool changed=std::wstring_view(text).substr(start,Length())!=input.substr(0,n);
        if(changed)text.replace(start,Length(),input.substr(0,n));
        caret=anchor=start+n;blinkAt=-1;
        return changed;
    }
    bool Type(std::wstring& text,wchar_t ch,size_t limit) {
        const wchar_t high=pending;pending=0;
        if(High(ch)){pending=ch;return false;}
        if(Low(ch)){
            if(!high)return false;
            const wchar_t pair[]{high,ch};
            return Insert(text,{pair,2},limit);
        }
        return ch>=32&&ch!=127&&Insert(text,{&ch,1},limit);
    }
    bool Paste(std::wstring& text,std::wstring_view input,size_t limit) {
        std::wstring line;
        FindEdit paste;
        for(wchar_t ch:input){
            if(ch==L'\r'||ch==L'\n'||line.size()>=limit)break;
            paste.Type(line,ch,limit);
        }
        return Insert(text,line,limit);
    }
};
}
