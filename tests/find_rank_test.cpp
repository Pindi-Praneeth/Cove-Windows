#include "../src/find_rank.h"
#include "../src/find_results_layout.h"
#include "../src/find_edit.h"
#include <cassert>
using namespace cove;
using namespace cove::ranking;
int main(){
    Query q(L"firefox");
    assert(q.Match(L"Firefox")==Exact);
    assert(q.Match(L"Firefox Developer Edition")==Prefix);
    assert(q.Match(L"Mozilla Firefox")==WordPrefix);
    assert(q.Match(L"Fire",L"Firefox inspired")==Weak);
    assert(q.Match(L"firefox.exe",{}, {},true)==Exact);
    assert(Query(L"display bri").Match(L"Brightness Display")==Token);
    assert(Query(L"wifi").Match(L"Wi-Fi",{},L"wifi")==Exact);
    assert(Query(L"silk").Match(L"Silk")==Exact);
    assert(Query(L"silk").Match(L"Cove Settings")==Missing);
    assert(Query(L"settings").Match(L"Windows Settings")==WordPrefix);
    assert(Query(L"settings").Match(L"Cove Settings",{},L"settings")==Exact);
    assert(Query(L"s").Match(L"Cove Settings",{},L"s")==Exact);
    std::vector<Row> rows={
        {{Weak,Category::Theme,L"firefox theme",3},0,false},
        {{Exact,Category::File,L"firefox.exe",10001},0,true},
        {{Exact,Category::App,L"firefox",10002},1,true},
        {{Exact,Category::Action,L"firefox",4},1,false},
        {{Exact,Category::Website,L"firefox",5},2,false}
    };
    std::sort(rows.begin(),rows.end(),[](const auto& a,const auto& b){return a.key<b.key;});
    assert((Ids(rows)==std::vector<int>{10002,4,5,10001,3}));
    assert(ResolveFindCommand({3,4},Ids(rows),0)==4);
    assert(ResolveFindCommand({3,4},Ids(rows),1)==1);
    assert(ResolveFindCommand({999},Ids(rows),0)==-1);
    PreserveShown(rows,{3,4});
    assert((Ids(rows)==std::vector<int>{3,4,10002,5,10001}));
    assert(rows[2].source==1&&rows[2].external);
    using namespace cove::indexed;
    assert(SearchMode(L"s")==Mode::Default);
    assert(SearchMode(L"s: display")==Mode::Settings);
    assert(SearchMode(L"file firefox")==Mode::Files);
    assert(SearchMode(L"app firefox")==Mode::Apps);
    assert(SearchMode(L"r: notes")==Mode::Recent);
    assert(LocalPath(QueryView(LR"(R:\notes.txt)")));
    FindEdit edit;std::wstring typed;
    for(wchar_t ch:L"Silk")if(ch)edit.Type(typed,ch,120);
    assert(typed==L"Silk"&&edit.caret==4);
}
