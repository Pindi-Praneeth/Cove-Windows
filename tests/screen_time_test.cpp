#include "screen_time_core.h"
#include <cassert>
int main(){
    using namespace activity;
    const int d=Civil(2024,2,29);
    assert(d && Civil(2024,3,1)==d+1 && !Civil(2023,2,29));
    Ledger s;
    auto sample=[&](int day,unsigned tick,const wchar_t* name,unsigned idle=0){
        s.Observe(day,tick,100000ull+tick,name,idle);
    };
    sample(d,1,L"Editor");assert(!s.tick && s.days.empty());
    s.enabled=true;
    sample(d,1,L"Editor");sample(d,1001,L"editor");
    sample(d,2001,L"B");sample(d,3001,L"editor");sample(d,4001,L"editor",300000);
    sample(d,5001,L"editor");s.Boundary();sample(d,6001,L"editor");
    s.Pause(true);sample(d,7001,L"editor");s.Pause(false);sample(d,8001,L"editor");
    sample(d,16001,L"editor");s.Observe(d,17001,999999,L"editor",0);
    sample(d+1,18001,L"editor");sample(d,19001,L"editor");
    assert(s.days.size()==1 && s.days[d].at(L"editor")==1000);
    for(int i=2;i<=9;++i){sample(d+i,1,L"app");sample(d+i,1001,L"app");}
    assert(s.days.size()==7 && s.days.begin()->first==d+3);
    assert(!Safe(L"C:\\private") && !Safe(L"lockapp") && !Safe(L"a\tb"));
    s={};assert(!s.enabled && s.days.empty());
    s.enabled=true;
    for(int i=0;i<150;++i){
        const auto app=L"app"+std::to_wstring(i);
        sample(d,1000,app.c_str());
        sample(d,2000,app.c_str());
        sample(d,2000,app.c_str());
    }
    assert(s.days.at(d).size()==128 && s.days.at(d).at(L"app1")==1000);
    s.Pause(true);s.Advance(d+7);
    assert(s.days.empty() && !s.Running());
}
