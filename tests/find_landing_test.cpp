#include "../src/find_history.h"
#include "../src/find_landing_layout.h"
#include "../src/find_results_layout.h"
#include <cassert>
using namespace cove;
using namespace cove::find_history;
int main(){
    History h;
    assert(h.Entries().empty());
    assert(h.Record(L"stopwatch",L"Stopwatch",Source::Command));
    const int watch=h.Entries().front().id;
    assert(h.Record(L"STOPWATCH",L"Stopwatch",Source::Command)&&h.Entries().size()==1&&h.Entries().front().id==watch);
    assert(h.Record(L"s",L"Cove Settings",Source::Command)&&h.Entries().front().query==L"Settings");
    assert(h.Record(L"app fire",L"Firefox",Source::App)&&h.Entries().front().query==L"app fire");
    assert(h.Record(L"a: Firefox",L"Firefox",Source::App)&&h.Entries().front().query==L"app Firefox");
    assert(h.Record(L"Perplexity",L"Perplexity",Source::Website));
    assert(h.Record(L"settings display",L"Display",Source::Setting));
    const auto n=h.Entries().size();
    for(const auto raw:{L"",L"all commands",L"themes",L"file secret",L"contains docs",L"recent work",LR"(C:\Users\Private)",L"https://example.com/",L"password",L"api key",L"one123secret",L"note groceries",L"calc twenty",L"task confidential",L"someone@example.com",L"abcdefghijklmnopqrstuvwxyz"}){
        assert(!h.Record(raw,raw,Source::Website));
    }
    assert(!h.Record(L"budget",L"budget",Source::File));
    assert(!h.Record(L"unrelated draft",L"Firefox",Source::App));
    assert(h.Entries().size()==n);
    for(const auto raw:{L"Calendar",L"Focus",L"Timer",L"Media",L"Paint",L"Notepad",L"Maps",L"Camera"})
        assert(h.Record(raw,raw,Source::App));
    assert(h.Entries().size()==kLimit&&!h.Find(watch));
    const int old=h.Entries().front().id;
    h.Clear();assert(h.Entries().empty()&&!h.Find(old));
    assert(h.Record(L"Timer",L"Timer",Source::Command)&&h.Entries().front().id>old);
    FindLandingLayout wide{FindLandingLayout::Columns(800),8,180},narrow{FindLandingLayout::Columns(190),8,180};
    assert(wide.cols==5&&wide.QuickRows()==1&&wide.Move(0,1,true)==5);
    assert(narrow.cols==2&&narrow.QuickRows()==3&&narrow.Move(0,1,true)==2);
    assert(narrow.Move(4,1,true)==5&&narrow.Move(5,-1,true)==4);
    assert(wide.Move(5,1,false)==6&&wide.ClearIndex()==wide.Count()-1);
    const auto off=narrow.Reveal(0,12);assert(off>0&&narrow.Top(12)+narrow.HeightOf(12)<=off+narrow.height+.01f);
    assert(narrow.InView(0,off)!=0);
    assert(ResolveFindCommand({watch,old},{h.Entries().front().id},0)==-1);
}
