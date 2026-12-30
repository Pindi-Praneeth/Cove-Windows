#include "snip_action_layout.h"
#include <cassert>
#include <cstdio>
using namespace cove::snip;
static bool overlap(Box a,Box b){return a.x<b.x+b.w&&b.x<a.x+a.w&&a.y<b.y+b.h&&b.y<a.y+a.h;}
int main(){
    for(int w=210;w<=1200;++w){
        const auto p=Plan(static_cast<float>(w));
        const Box all[]={p.title,p.shortcut,p.folder,p.area,p.screen,p.record,p.delays[0],p.delays[1],p.delays[2],p.delays[3]};
        for(size_t i=0;i<std::size(all);++i){
            const auto a=all[i];assert(a.x>=0&&a.y>=0&&a.w>0&&a.h>0&&a.x+a.w<=w+.001f&&a.y+a.h<=p.height+.001f);
            for(size_t j=i+1;j<std::size(all);++j)assert(!overlap(a,all[j]));
        }
        assert(p.area.w==p.screen.w&&p.area.h==p.screen.h&&p.area.h>=32);
    }
    puts("Snip action geometry, 991 widths: PASS");
}