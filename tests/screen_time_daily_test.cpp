#include "screen_time_daily.h"
#include <cassert>
int main(){
    using namespace activity;
    const int day=Civil(2026,12,25);
    Ledger data;
    data.enabled=true;data.today=day;data.days[day][L"editor"]=44000;
    data.days[day-6][L"\u65e5"]=500;
    std::string file;
    assert(Encode(data,file));
    Ledger restored;
    assert(Decode(file,day,restored) && restored.days==data.days && !restored.enabled && !restored.tick);
    assert(Decode(file,day+1,restored) && restored.dirty && restored.days.size()==1);
    const auto prior=restored.days;
    for(size_t n=0;n<file.size();++n)assert(!Decode(file.substr(0,n),day,restored));
    assert(!Decode(file+"x",day,restored) && !Decode(file,day-1,restored));
    assert(!Decode("20261225\t8\t400\teditor\n",day,restored));
    auto bad=file;
    bad[9]='2';assert(!Decode(bad,day,restored));
    bad=file;bad[14]=8;assert(!Decode(bad,day,restored));
    bad=file;bad.back()=static_cast<char>(0xd8);assert(!Decode(bad,day,restored));
    assert(!Decode(std::string(MaxDailyBytes+1,'a'),day,restored));
    assert(restored.days==prior);
    assert(Decode(file,day+7,restored) && restored.days.empty());
    data.days[day][L"other"]=DayLimit;
    assert(!Encode(data,bad));
    data.days[day].clear();data.days[day][L"bad/path"]=1;
    assert(!Encode(data,bad));
    assert(!SlowCommit(0)&&!SlowCommit(99)&&SlowCommit(100)&&SlowCommit(1000));
    Batch b{100};assert(!b.Due(60099,true) && b.Due(60100,true) && !b.Due(90100,false));
}
