#include "launch_drag_policy.h"
#include <cassert>
#include <cstdio>
using namespace cove::launch;
int main(){
    ReorderDrag d; assert(!d.Pending());d.Begin(0,10,10);
    d.Move(13,13); assert(d.Pending()&&!d.moved);
    d.Move(16,10); assert(d.moved);d.Move(10,10);assert(d.moved);
    d.Reset();assert(!d.Pending()&&!d.moved);
    // Grid body and rail outside boundaries; partial last row maps to last item.
    assert(GridSlot(1,1,300,160,100,50,0,3,8)==0);
    assert(GridSlot(250,110,300,160,100,50,0,3,8)==7);
    assert(GridSlot(300,110,300,160,100,50,0,3,8)==-1);
    assert(GridSlot(1,151,300,160,100,50,0,3,8)==-1);
    assert(GridSlot(5,5,200,100,100,50,50,2,8)==2);
    assert(GridSlot(-1,2,300,160,100,50,0,3,8)==-1);
    // All permutations and first/last moves match preview order and preserve others.
    for(int from=0;from<8;++from)for(int to=0;to<8;++to){
        std::vector<int> a={0,1,2,3,4,5,6,7};
        Reorder(a,from,to);assert(a[to]==from);
        for(int i=0;i<8;++i)assert(a[i]==PreviewIndex(i,from,to));
        std::sort(a.begin(),a.end());
        for(int i=0;i<8;++i)assert(a[i]==i);
    }
    puts("Launch drag threshold, grid geometry, cancellation and all 64 insertion permutations passed");
}
