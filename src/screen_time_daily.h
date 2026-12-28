#pragma once
#include "screen_time_core.h"
#include <string_view>

namespace activity {
// Fixed little-endian integers, BMP basename units, never consent or timestamps.
// DPAPI authenticates the envelope. Reject the entire record on a bad field.
constexpr size_t MaxDailyBytes=192*1024;
constexpr uint64_t DayLimit=26ull*3600*1000;
inline void Put(std::string& out,uint32_t value) {
    for(unsigned i=0;i<4;++i)out.push_back(static_cast<char>((value>>(8*i))&255u));
}
inline bool Encode(const Ledger& data,std::string& out) {
    if(data.today<Civil(2000,1,1) || data.today>Civil(9999,12,31) || data.days.size()>7)return false;
    std::string bytes="CoveDaily1";
    Put(bytes,static_cast<uint32_t>(data.today));
    Put(bytes,static_cast<uint32_t>(data.days.size()));
    for(const auto& [date,apps]:data.days){
        if(date<Civil(2000,1,1) || date<data.today-6 || date>data.today || apps.empty() || apps.size()>128)return false;
        Put(bytes,static_cast<uint32_t>(date));
        Put(bytes,static_cast<uint32_t>(apps.size()));
        uint64_t sum=0;
        for(const auto& [name,ms]:apps){
            if(!Safe(name) || !ms || ms>DayLimit-sum)return false;
            sum+=ms;
            Put(bytes,static_cast<uint32_t>(ms));
            Put(bytes,static_cast<uint32_t>(name.size()));
            for(wchar_t c:name){
                bytes.push_back(static_cast<char>(c&255));
                bytes.push_back(static_cast<char>((c>>8)&255));
            }
        }
    }
    if(bytes.size()>MaxDailyBytes)return false;
    out=std::move(bytes);
    return true;
}
inline bool Decode(std::string_view bytes,int today,Ledger& out){
    if(bytes.size()>MaxDailyBytes || !bytes.starts_with("CoveDaily1"))return false;
    bytes.remove_prefix(10);
    bool valid=true;
    auto number=[&]() -> uint32_t {
        if(bytes.size()<4){valid=false;return 0;}
        uint32_t v=0;
        for(unsigned i=0;i<4;++i)v|=static_cast<uint32_t>(static_cast<unsigned char>(bytes[i]))<<(8*i);
        bytes.remove_prefix(4);
        return v;
    };
    Ledger parsed;
    const auto saved=number(), count=number();
    if(today<Civil(2000,1,1) || today>Civil(9999,12,31) ||
       saved<static_cast<uint32_t>(Civil(2000,1,1)) || saved>static_cast<uint32_t>(today) || count>7)return false;
    parsed.today=static_cast<int>(saved);
    uint32_t previous=0;
    for(uint32_t i=0;i<count;++i){
        const auto day=number(), size=number();
        if(day<static_cast<uint32_t>(Civil(2000,1,1)) || day<=previous || day<saved-6 || day>saved || !size || size>128)return false;
        previous=day;
        uint64_t sum=0;
        auto& apps=parsed.days[static_cast<int>(day)];
        for(uint32_t k=0;k<size;++k){
            const auto ms=number(), n=number();
            if(!ms || ms>DayLimit-sum || !n || n>96 || bytes.size()<2*n)return false;
            sum+=ms;
            std::wstring name;
            for(uint32_t j=0;j<n;++j){
                const auto lo=static_cast<unsigned char>(bytes[0]),hi=static_cast<unsigned char>(bytes[1]);
                name.push_back(static_cast<wchar_t>(lo+256*hi));
                bytes.remove_prefix(2);
            }
            if(!Safe(name) || !apps.emplace(name,ms).second)return false;
        }
    }
    if(!valid || !bytes.empty())return false;
    parsed.Advance(today);
    out=std::move(parsed);
    return true;
}
// Observed slow synchronous disk work stops future automatic writes until
// explicit Resume. This is not a timeout for the first slow operation.
inline bool SlowCommit(uint64_t durationMs){return durationMs>=100;}
struct Batch {
    uint64_t savedAt=0;
    bool Due(uint64_t now,bool dirty) const {
        return dirty && (now<savedAt || now-savedAt>=60000);
    }
};
}
