#include "dashboard_insights.h"
#include <cassert>
#include "system_trends_policy.h"
using namespace sys::dashboard;
int main() {
    static_assert(Extras(-1)==0 && Extras(0)==0 && Extras(5)==(Spotlight|Trends) && Extras(15)==7);
    static_assert(Demand(Spotlight,true,true,false,false)==Spotlight);
    static_assert(!Demand(Spotlight,false,true,false,false));
    static_assert(!Demand(Spotlight,true,false,false,false));
    static_assert(!Demand(Spotlight,true,true,true,false));
    static_assert(!Demand(Spotlight,true,true,false,true));
    static_assert(!Demand(0,true,true,false,false));
    static_assert(Demand(Trends,true,true,false,false)==Trends);
    static_assert(!Demand(Trends,true,false,false,false));
    using namespace cove::trends;
    static_assert(Normalize(-1)==Default && Normalize(0)==Default && Normalize(Default)==Default);
    static_assert(Slot(Next(Default,2),2)==Disk && !Has(Next(Default,2),Gpu));
    static_assert(Third(-1)==Gpu && Third(Network)==Network);
    static_assert(VisibleCount(127)==4 && VisibleCount(127|ThreeCharts)==3);
    static_assert(HasVisible(Default,Network,127) && !HasVisible(Default,Network,127|ThreeCharts));
    static_assert(Slot(NextVisible(Default,2,127|ThreeCharts),2)==Disk);
    static_assert(Normalize(NextVisible(NextVisible(Default,2,127|ThreeCharts),2,127|ThreeCharts))==NextVisible(NextVisible(Default,2,127|ThreeCharts),2,127|ThreeCharts));
    static_assert(ValidExe(L"C:\\Program Files\\Argus\\Argus.exe"));
    static_assert(ValidExe(L"D:\\Tools\\Task.EXE"));
    static_assert(!ValidExe(L"argus.exe") && !ValidExe(L"C:\\argus.exe --start") && !ValidExe(L"C:\\..\\task.exe"));
    static_assert(!ValidExe(L"\\\\server\\task.exe") && !ValidExe(L"C:\\task.lnk") && !ValidExe(L"C:\\task.exe:stream"));
    std::vector<Group> groups{{L"A",30,42},{L"B",30,66},{L"C",22,43},{L"D",14,23},
                              {L"E",9,15},{L"F",3,11},{L"G",0,1500},{L"H",0,1500}};
    const auto leaders = Leaders(groups,100,3000);
    assert(leaders.valid && leaders.baseline && leaders.cpuName==L"A" && leaders.cpu==.30);
    assert(leaders.ramName==L"G" && leaders.bytes==1500);
    assert(leaders.Fresh(7000) && !leaders.Fresh(7001) && !leaders.Fresh(2999));
    const auto warm = Leaders(groups,0,3000);
    assert(!warm.baseline && warm.cpuName.empty() && warm.ramName==L"G");
    const auto idle = Leaders({{L"Quiet",0,10}},100,3000);
    assert(idle.baseline && idle.cpuName.empty() && idle.cpu==0 && idle.bytes==10);
    const auto empty = Leaders({},100,3000);
    assert(empty.valid && empty.ramName.empty() && !sys::ProcLeaders{}.Fresh(3000));
    assert(Leaders({{L"Same",300,123}},100,1).cpu==1.);
}
