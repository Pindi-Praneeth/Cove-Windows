#pragma once
// Pure selection geometry: no clipboard, files, registry or background work.
#include <algorithm>
#include <cstdint>
#include <cmath>
#include <unordered_set>
#include <vector>
#include <utility>

namespace cove::shelfselect {
using Selection=std::unordered_set<uint64_t>;
struct Point{float x=0,y=0;};
struct Box{float l=0,t=0,r=0,b=0;};
struct Tile{uint64_t id;Box box;};
inline bool Inside(Box b,Point p){return p.x>=b.l&&p.x<=b.r&&p.y>=b.t&&p.y<=b.b;}
inline bool Intersects(Box a,Box b){return std::max(a.l,b.l)<std::min(a.r,b.r)&&std::max(a.t,b.t)<std::min(a.b,b.b);}
inline Box Clip(Box a,Box b){return {std::max(a.l,b.l),std::max(a.t,b.t),std::min(a.r,b.r),std::min(a.b,b.b)};}
inline Point Clamp(Box b,Point p){return {std::clamp(p.x,b.l,b.r),std::clamp(p.y,b.t,b.b)};}
inline Box Normalize(Point a,Point b){return {std::min(a.x,b.x),std::min(a.y,b.y),std::max(a.x,b.x),std::max(a.y,b.y)};}
inline bool SameBox(Box a,Box b){return std::fabs(a.l-b.l)<.5f&&std::fabs(a.t-b.t)<.5f&&std::fabs(a.r-b.r)<.5f&&std::fabs(a.b-b.b)<.5f;}
inline uint64_t HitTile(Point p,const std::vector<Tile>& tiles,float scroll=0){
    p.y+=scroll;for(const auto& tile:tiles)if(Inside(tile.box,p))return tile.id;
    return 0;
}
inline bool CanStart(Box area,Point p,const std::vector<Tile>& tiles,bool rail,bool selectMode=false,float scroll=0){
    if(!Inside(area,p)||(rail&&p.x>=area.r-11.f))return false;
    return selectMode||!HitTile(p,tiles,scroll);
}
// Time-based edge acceleration, measured in DIPs, not frame count. A stopped
// pointer keeps moving through content; bounds and clamped time prevent jumps.
inline float EdgeScroll(Box area,Point p,float current,float maximum,float dt){
    if(maximum<=0||area.b<=area.t)return 0;
    if(p.x<area.l-32.f||p.x>area.r+32.f)return std::clamp(current,0.f,maximum);
    const float band=std::min(42.f,(area.b-area.t)*.25f);
    const float up=std::clamp((area.t+band-p.y)/band,0.f,1.f);
    const float down=std::clamp((p.y-(area.b-band))/band,0.f,1.f);
    const float velocity=720.f*(down*down-up*up);
    return std::clamp(current+velocity*std::clamp(dt,0.f,.06f),0.f,maximum);
}
inline void Toggle(Selection& selected,uint64_t id){if(!selected.erase(id))selected.insert(id);}
inline void PickRange(Selection& selected,const std::vector<uint64_t>& order,uint64_t anchor,uint64_t id,bool additive){
    if(!additive)selected.clear();
    auto a=std::find(order.begin(),order.end(),anchor),b=std::find(order.begin(),order.end(),id);
    if(b==order.end())return;
    if(a==order.end())a=b;
    if(b<a)std::swap(a,b);
    selected.insert(a,b+1);
}
struct Gesture{
    bool active=false,dragging=false,additive=false;
    Point origin{},pointer{}; // absolute content coordinates, not screen
    Box area{};
    float offset=0;
    uint64_t clickId=0;
    Selection before;
    void Begin(Box view,Point at,const Selection& existing,bool ctrl,float scroll=0,uint64_t clicked=0){
        active=true;dragging=false;additive=ctrl;area=view;offset=scroll;
        origin=pointer=Clamp(view,at);origin.y+=scroll;pointer=origin;
        clickId=clicked;before=existing;
    }
    Box Rect() const{return Normalize(origin,pointer);}
    Box VisibleRect() const{auto r=Rect();r.t-=offset;r.b-=offset;return Clip(r,area);}
    bool PastThreshold(Point p,float scroll) const{
        p=Clamp(area,p);p.y+=scroll;
        const float dx=p.x-origin.x,dy=p.y-origin.y;return dx*dx+dy*dy>36.f;
    }
    bool Advance(Point p,Selection& selected,const std::vector<Tile>& tiles,bool released,float scroll=0){
        offset=scroll;pointer=Clamp(area,p);pointer.y+=scroll;
        float dx=pointer.x-origin.x,dy=pointer.y-origin.y;
        dragging=dragging||dx*dx+dy*dy>36.f;
        Selection next=before;
        if(released&&!dragging&&clickId){Toggle(next,clickId);}
        else if(dragging||released){
            if(!additive)next.clear();
            if(dragging)for(const auto& tile:tiles)if(Intersects(Rect(),tile.box)){
                if(additive)Toggle(next,tile.id);else next.insert(tile.id);
            }
        }
        if(next==selected)return false;
        selected=std::move(next);return true;
    }
    void End(){active=false;dragging=false;clickId=0;before.clear();}
    void Cancel(Selection& selected){if(active)selected=before;End();}
};
}
