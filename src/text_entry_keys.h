#pragma once
#include "find_edit.h"
#include <array>

namespace cove::text_entry {
enum class InputKind {Text,Phrase,Hex,Secret,SecretUnicode};
inline bool Accept(wchar_t ch,InputKind kind){
    if(kind==InputKind::Secret)return ch>=32&&ch<127;
    if(kind==InputKind::Hex)return std::iswxdigit(ch)!=0;
    if(kind==InputKind::Phrase)return std::iswalpha(ch)||ch==L' '||ch==L'\'';
    return ch>=32&&ch!=127;
}
inline void Wipe(std::wstring& text){volatile wchar_t* p=text.data();for(size_t i=0;i<text.size();++i)p[i]=0;}
inline bool SecretReplace(FindEdit& edit,std::wstring& text,std::wstring_view insertion,size_t cap=63){
    edit.Clamp(text);edit.pending=0;
    const size_t start=edit.Start(),length=edit.Length(),retained=text.size()-length;
    const size_t maxSize=(std::min)(cap,size_t(64));
    const size_t n=FindEdit::Boundary(insertion,maxSize-(std::min)(retained,maxSize));
    if((!length&&!n)||retained+n>maxSize)return false;
    std::array<wchar_t,65> result{};
    std::copy_n(text.begin(),start,result.begin());
    std::copy_n(insertion.begin(),n,result.begin()+start);
    std::copy(text.begin()+start+length,text.end(),result.begin()+start+n);
    Wipe(text);text.assign(result.data(),retained+n);
    volatile wchar_t* ptr=result.data();for(size_t i=0;i<result.size();++i)ptr[i]=0;
    edit.anchor=edit.caret=start+n;return true;
}
inline bool EraseSecret(FindEdit& edit,std::wstring& text,bool forward,bool word=false,size_t cap=63){
    edit.Clamp(text);if(!edit.Length())edit.anchor=edit.Step(text,forward,word);
    return SecretReplace(edit,text,{},cap);
}
template<class Read,class Copy>
bool Character(FindEdit& edit,std::wstring& text,wchar_t ch,size_t cap,InputKind kind,Read read,Copy copy){
    const bool secret=kind==InputKind::Secret||kind==InputKind::SecretUnicode;
    if(ch==1){edit.All(text);return false;}
    if(ch==3||ch==24){
        if(secret)return false;
        edit.Clamp(text);
        return edit.Length()&&copy(text.substr(edit.Start(),edit.Length()))&&ch==24&&edit.Erase(text,false);
    }
    if(ch==8||ch==127)return secret?EraseSecret(edit,text,false,ch==127,cap):edit.Erase(text,false,ch==127);
    if(ch==22){
        auto input=read();std::wstring filtered;
        for(wchar_t c:input){
            if(c==L'\r'||c==L'\n'||filtered.size()>=cap)break;
            if(Accept(c,kind))filtered+=kind==InputKind::Hex?static_cast<wchar_t>(towupper(c)):c;
        }
        // Secret Unicode paste must have well-formed UTF-16 (no orphan halves).
        if(kind==InputKind::SecretUnicode){
            size_t out=0;
            for(size_t i=0;i<filtered.size();++i){
                const auto c=filtered[i];
                if(FindEdit::High(c)){if(i+1<filtered.size()&&FindEdit::Low(filtered[i+1])){filtered[out++]=c;filtered[out++]=filtered[++i];}}
                else if(!FindEdit::Low(c))filtered[out++]=c;
            }
            for(size_t i=out;i<filtered.size();++i)filtered[i]=0;
            filtered.resize(out);
        }
        const bool changed=secret?(!filtered.empty()&&SecretReplace(edit,text,filtered,cap)):edit.Paste(text,filtered,cap);
        if(secret){Wipe(input);Wipe(filtered);}
        return changed;
    }
    if(!Accept(ch,kind))return false;
    if(kind==InputKind::SecretUnicode){
        const auto high=edit.pending;edit.pending=0;
        if(FindEdit::High(ch)){edit.pending=ch;return false;}
        if(FindEdit::Low(ch)){
            if(!FindEdit::High(high))return false;
            wchar_t pair[]{high,ch};const bool changed=SecretReplace(edit,text,{pair,2},cap);
            volatile wchar_t* ptr=pair;ptr[0]=ptr[1]=0;return changed;
        }
    }
    return secret?SecretReplace(edit,text,{&ch,1},cap):edit.Type(text,kind==InputKind::Hex?static_cast<wchar_t>(towupper(ch)):ch,cap);
}
}
