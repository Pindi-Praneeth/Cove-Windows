#include "../src/now_tasks_layout.h"
#include <cassert>
#include <cstdio>
int main(){
    using namespace cove;
    assert(LayoutNowTasks(65).listHeight==0);
    for(float w:{80.f,140.f,234.f,235.f,280.f,400.f})for(int h=66;h<600;++h){
        const auto l=LayoutNowTasks(static_cast<float>(h),w);
        assert(l.fieldTop>=l.events);
        assert(l.listTop>=l.fieldTop+kNowTaskComposer+5);
        assert(l.listHeight>=34);
        assert(l.listTop+l.listHeight==static_cast<float>(h));
        assert(l.listHeight>=kNowTaskRow);
        assert(l.composerWidth<=w);
        if(l.inlineHeading)assert(w-l.composerWidth-8>=86.f);
    }
    const auto compact=LayoutNowTasks(148,280);
    assert(compact.events==36&&compact.inlineHeading&&compact.listHeight>=2*kNowTaskRow);
    const auto ordinary=LayoutNowTasks(173,280);
    assert(ordinary.listHeight>=3*kNowTaskRow);
    assert(!LayoutNowTasks(173,150).inlineHeading&&LayoutNowTasks(173,150).count>0);
    puts("Now agenda: date summary, compact composer, rows and scroll room protected across 3204 responsive layouts");
}
