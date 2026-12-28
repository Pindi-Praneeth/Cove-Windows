#pragma once
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <map>
#include <string>

namespace activity {
using Day = std::map<std::wstring, uint64_t>;
using Week = std::map<int, Day>;
inline int Civil(int y, unsigned m, unsigned d) {
    using namespace std::chrono;
    if (y<2000 || y>9999 || m>12 || d>31) return 0;
    const year_month_day date{year{y},month{m},day{d}};
    return date.ok() ? static_cast<int>(sys_days{date}.time_since_epoch().count()) : 0;
}
inline bool Safe(const std::wstring& name) {
    if (name.empty() || name.size()>96 || name.find_first_of(L"/\\:<>|?*\"")!=std::wstring::npos) return false;
    for (auto c:name) if (c<32 || (c>=127 && c<=159) || (c>=0xd800 && c<=0xdfff) ||
        (c>=0x202a && c<=0x202e) || (c>=0x2066 && c<=0x2069)) return false;
    return name!=L"lockapp" && name!=L"logonui" && name!=L"applicationframehost" &&
           name!=L"shellexperiencehost" && name!=L"explorer" && name!=L"cove";
}
struct Ledger {
    Week days;
    int today=0;
    bool enabled=false, paused=false, dirty=false;
    uint64_t tick=0, wall=0;
    std::wstring last;
    void Boundary() { tick=wall=0; last.clear(); }
    bool Running() const { return enabled && !paused; }
    void Pause(bool value) { paused=value; Boundary(); }
    void Advance(int date) {
        if(date<=today)return;
        Boundary(); today=date;
        while(!days.empty() && days.begin()->first<date-6) {days.erase(days.begin());dirty=true;}
    }
    void Observe(int date,uint64_t now,uint64_t utc,std::wstring app,uint32_t idle) {
        if (!Running() || !date || date<today) { Boundary(); return; }
        Advance(date);
        for(auto& c:app) if(c>=L'A' && c<=L'Z') c=static_cast<wchar_t>(c+32);
        if (idle>=300000 || !Safe(app) || !now || !utc) { Boundary(); return; }
        if (tick && now>tick && now-tick<=2500 && utc>=wall && utc-wall<=3000 && app==last) {
            const auto elapsed=now-tick, real=utc-wall;
            if(elapsed<=real+500 && real<=elapsed+500) {
                auto& entries=days[date];
                const auto& key=app;
                if(entries.size()<128 || entries.count(key)) {
                    entries[key]+=elapsed;
                    dirty=true;
                }
            }
        }
        tick=now; wall=utc; last=std::move(app);
    }
};
}
