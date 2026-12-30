#pragma once
#include <algorithm>
#include <vector>

namespace cove::launch {
// A drag is local presentation state, never persisted until a valid release.
struct ReorderDrag {
    int source=-1;
    float startX=0, startY=0;
    bool moved=false;
    void Reset() { *this={}; }
    void Begin(int i,float x,float y) { source=i; startX=x; startY=y; moved=false; }
    bool Pending() const { return source>=0; }
    void Move(float x,float y) {
        const float dx=x-startX,dy=y-startY;
        if(Pending()&&dx*dx+dy*dy>=36.f)moved=true;
    }
};
inline int GridSlot(float x,float y,float width,float height,float step,float row,float scroll,int cols,int count) {
    if(x<0||x>=width||y<0||y>=height||step<=0||row<=0||cols<=0||count<=0)return -1;
    const float contentY=y+scroll;
    if(contentY<0||contentY>=static_cast<float>((count+cols-1)/cols)*row)return -1;
    const int col=(std::min)(cols-1,static_cast<int>(x/step));
    return (std::min)(count-1,static_cast<int>(contentY/row)*cols+col);
}
// Map each visual slot back to its original model index. This shifts the intervening
// links rather than swapping a distant pair; every preview is based on the saved order.
inline int PreviewIndex(int slot,int from,int to) {
    if(from<0||to<0||from==to)return slot;
    if(slot==to)return from;
    if(from<to&&slot>=from&&slot<to)return slot+1;
    if(from>to&&slot>to&&slot<=from)return slot-1;
    return slot;
}
template<class T> void Reorder(std::vector<T>& links,int from,int to) {
    if(from<0||to<0||from==to||from>=static_cast<int>(links.size())||to>=static_cast<int>(links.size()))return;
    if(from<to)std::rotate(links.begin()+from,links.begin()+from+1,links.begin()+to+1);
    else std::rotate(links.begin()+to,links.begin()+from,links.begin()+from+1);
}
}
