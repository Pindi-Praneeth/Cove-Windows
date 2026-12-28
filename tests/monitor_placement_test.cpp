#include "../src/monitor_placement.h"
#include <cassert>
int main() {
    using namespace cove;
    MonitorPlacements p;
    p[L"screen\\a"].width[0]=720; p[L"screen\\a"].position[0]=240;
    p[L"screen\\a"].width[1]=480; p[L"screen\\a"].position[1]=930;
    p[L"screen\\b"].width[0]=560; p[L"screen\\b"].position[0]=0;
    auto decoded=DecodeMonitorPlacements(EncodeMonitorPlacements(p));
    assert(decoded.size()==2);
    assert(decoded.at(L"screen\\a").width[0]==720 && decoded.at(L"screen\\a").position[1]==930);
    assert(decoded.at(L"screen\\b").width[1]==-1 && decoded.at(L"screen\\b").position[0]==0);
    auto malformed=DecodeMonitorPlacements(L"bad\tx\t1\t2\t3\ntrailing\t1\t2\t3\t4\t5\ngood\t9999\t9999\t-1\t-1\r\n");
    assert(malformed.size()==1 && malformed.at(L"good").width[0]==800 && malformed.at(L"good").position[0]==1000);
    auto top=PlaceQuickShelf(0,0,1920,1040,1000,300,800,400);
    assert(top.x==600&&top.y==308);
    auto bottom=PlaceQuickShelf(-1920,-150,0,900,-10,895,800,400);
    assert(bottom.x==-800&&bottom.y==487);
    auto tiny=PlaceQuickShelf(0,0,200,180,0,0,300,300);
    assert(tiny.x==0&&tiny.y==0);
    for(int x=-1920;x<0;x+=11)for(int y=-150;y<900;y+=23){
       auto q=PlaceQuickShelf(-1920,-150,0,900,x,y,800,400);
       assert(q.x>=-1920 && q.x+800<=0 && q.y>=-150 && q.y+400<=900);
    }
}
