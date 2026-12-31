#include "shelf_visible_rows.h"
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <random>
#include <vector>

struct Case { size_t count, columns; float origin, h, gap, top, bottom; };
struct Summary { size_t n=0; uint64_t sum=0; bool operator==(const Summary&) const=default; };
Summary Scan(const Case& c, bool window) {
    auto range=window?cove::shelfgrid::VisibleItems(c.count,c.columns,c.origin,c.h,c.gap,c.top,c.bottom):cove::shelfgrid::ItemRange{0,c.count};
    Summary out;
    for(size_t i=range.first;i<range.end;++i) {
        const float y=c.origin+static_cast<float>(i/c.columns)*(c.h+c.gap);
        const float x=12.f+static_cast<float>(i%c.columns)*132.5f;
        if (y+c.h<c.top||y>c.bottom) continue;
        ++out.n; out.sum=out.sum*31u+(i+1)*123u+static_cast<uint64_t>(x);
    }
    return out;
}
int main() {
    std::mt19937 rng(20261230);
    for(int i=0;i<25000;++i) {
        size_t n=rng()%2001u,cols=1+rng()%12u;
        float h=20.f+static_cast<float>(rng()%140u)*.75f,gap=static_cast<float>(rng()%17u)*.5f;
        float origin=5.25f-(h+gap)*static_cast<float>(rng()%((n/cols)+4u));
        float top=5.25f+static_cast<float>(rng()%16u)*.25f;
        Case c{n,cols,origin,h,gap,top,top+static_cast<float>(rng()%900u)*.5f};
        if(!(Scan(c,false)==Scan(c,true))) return 1;
    }
    for(size_t cols=1; cols<=8; ++cols)for(float edge:{0.f,100.f,103.f,108.f,127.f,208.f}){
        Case c{97, cols, -5.f, 105.f, 8.f, edge,edge};
        if(!(Scan(c,false)==Scan(c,true))) return 2;
    }
    std::vector<Case> fixture; fixture.reserve(10000);
    for(int i=0;i<10000;++i) fixture.push_back({2000,4,26.f-static_cast<float>(rng()%50000u),116.f,7.f,26.f,380.f});
    auto measure=[&](bool window){
        uint64_t checksum=0; size_t visited=0;
        const auto start=std::chrono::steady_clock::now();
        for(const auto& c:fixture){const auto r=Scan(c, window); checksum+=r.sum+r.n;}
        const double ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
        for(const auto& c:fixture){ auto range=window?cove::shelfgrid::VisibleItems(c.count,c.columns,c.origin,c.h,c.gap,c.top,c.bottom):cove::shelfgrid::ItemRange{0,c.count}; visited+=range.end-range.first; }
        std::printf("%s %.3f ms visited %zu checksum %llu\n",window?"window":"scan",ms,visited,static_cast<unsigned long long>(checksum));
        return checksum;
    };
    for(int i=0;i<3;++i){if(measure(i%2==1)!=measure(i%2==0))return 3;}
    std::puts("25000 randomized and 48 edge parity cases passed");
}
