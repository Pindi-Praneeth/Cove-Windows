#include "../src/cove_logic.h"
#include <cassert>
int main() {
    using namespace cove;
    for(float dpi:{1.f,1.25f,1.5f,2.f}){
        // Negative origin and a taskbar reducing the usable vertical span.
        for(int pos:{0,150,500,850,1000}){
            const int lo=-1000,hi=40;
            const int len=IslandAlongPixels(lo,hi,560,dpi);
            int at=IslandAlongStart(lo,hi,len,400,pos,dpi,true);
            assert(at>=lo&&at+len<=hi);
            auto center=IslandBodyCenter((float)lo,(float)hi,400*dpi,(float)len,(float)pos,12*dpi);
            assert(std::fabs(at+len/2.f-center)<=.51f);
            int open=IslandAlongStart(lo,hi,800,400,pos,dpi,false);
            assert(open>=lo&&open+800<=hi);
            int tiny=IslandAlongPixels(0,240,800,dpi);
            int tinyAt=IslandAlongStart(0,240,tiny,800,pos,dpi,true);
            assert(tinyAt>=0&&tinyAt+tiny<=240);
        }
    }
    assert(IslandAlongStart(-1000,40,400,400,0,1,true)<IslandAlongStart(-1000,40,400,400,1000,1,true));
}
