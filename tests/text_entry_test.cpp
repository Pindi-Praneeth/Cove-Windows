#include "../src/text_entry_keys.h"
#include <cassert>
using namespace cove;
using namespace cove::text_entry;
int main(){
    FindEdit e;std::wstring value=L"AlphaBeta", copied;int copies=0,reads=0;
    auto read=[&]{++reads;return std::wstring(L"new\r\nsecond");};
    auto copy=[&](const auto& selected){++copies;copied=selected;return true;};
    e.Set(value,5);assert(Character(e,value,L'-',20,InputKind::Text,read,copy)&&value==L"Alpha-Beta");
    e.Move(value,false,false,false);e.Move(value,true,true,false);
    assert(e.Length()==1);
    assert(!Character(e,value,3,20,InputKind::Text,read,copy)&&copied==L"-"&&copies==1);
    assert(Character(e,value,24,20,InputKind::Text,read,copy)&&value==L"AlphaBeta");
    assert(Character(e,value,22,20,InputKind::Text,read,copy)&&value==L"AlphanewBeta");
    Character(e,value,1,20,InputKind::Text,read,copy);assert(e.Length()==value.size());
    assert(Character(e,value,L'Z',20,InputKind::Text,read,copy)&&value==L"Z");
    assert(Character(e,value,8,20,InputKind::Text,read,copy)&&value.empty());
    std::wstring pair=L"ab";e={};e.Set(pair,1);
    Character(e,pair,0xd83d,4,InputKind::Text,read,copy);
    assert(Character(e,pair,0xde00,4,InputKind::Text,read,copy)&&pair.size()==4);
    assert(e.Erase(pair,false)&&pair==L"ab");
    e.All(pair);assert(Character(e,pair,22,2,InputKind::Text,read,copy)&&pair==L"ne");
    std::wstring hex=L"ABCDEF";e={};e.All(hex);
    assert(!Character(e,hex,L'G',6,InputKind::Hex,read,copy)&&hex==L"ABCDEF");
    assert(Character(e,hex,L'b',6,InputKind::Hex,read,copy)&&hex==L"B");
    std::wstring phrase=L"hello";e={};e.All(phrase);
    assert(!Character(e,phrase,L'7',21,InputKind::Phrase,read,copy)&&phrase==L"hello");
    std::wstring secret=L"abc12345";e={};e.Set(secret,3);e.Move(secret,true,true,false);
    const int prior=copies;
    assert(!Character(e,secret,3,63,InputKind::Secret,read,copy)&&copies==prior);
    assert(!Character(e,secret,24,63,InputKind::Secret,read,copy)&&copies==prior);
    assert(Character(e,secret,L'X',63,InputKind::Secret,read,copy)&&secret==L"abcX2345");
    e.Set(secret,4);assert(EraseSecret(e,secret,true)&&secret==L"abcX345");
    e.All(secret);assert(Character(e,secret,22,63,InputKind::Secret,read,copy)&&secret==L"new");
    assert(!Character(e,secret,0xd83d,63,InputKind::Secret,read,copy));
    assert(reads==3);
}
