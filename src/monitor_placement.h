#pragma once
#include <algorithm>
#include <map>
#include <string>

namespace cove {
struct MonitorIsland {
    int width[2]={-1,-1};
    int position[2]={-1,-1};
};
using MonitorPlacements=std::map<std::wstring,MonitorIsland>;

inline bool ValidMonitorId(const std::wstring& id) {
    return !id.empty()&&id.size()<=1024&&id.find_first_of(L"\t\r\n")==std::wstring::npos;
}
inline int PlacementWidth(int v) { return v<0?-1:(std::clamp)(v,360,800); }
inline int PlacementPosition(int v) { return v<0?-1:(std::clamp)(v,0,1000); }
inline std::wstring EncodeMonitorPlacements(const MonitorPlacements& all) {
    std::wstring result;
    for(const auto& [id,p]:all) if(ValidMonitorId(id)) {
        result+=id+L"\t"+std::to_wstring(p.width[0])+L"\t"+std::to_wstring(p.position[0])+L"\t"+
            std::to_wstring(p.width[1])+L"\t"+std::to_wstring(p.position[1])+L"\n";
    }
    return result;
}
inline bool PlacementNumber(const std::wstring& s,int& out) {
    if(s.empty()||s.size()>6)return false;
    const bool neg=s[0]==L'-';
    if(neg&&s.size()==1)return false;
    int v=0;
    for(size_t i=neg?1:0;i<s.size();++i) {
        if(s[i]<L'0'||s[i]>L'9')return false;
        v=v*10+s[i]-L'0';
    }
    out=neg?-v:v;return true;
}
inline MonitorPlacements DecodeMonitorPlacements(const std::wstring& all) {
    MonitorPlacements result;
    for(size_t start=0;start<all.size()&&result.size()<64;) {
        size_t end=all.find(L'\n',start);if(end==std::wstring::npos)end=all.size();
        std::wstring line=all.substr(start,end-start);start=end+1;
        if(!line.empty()&&line.back()==L'\r')line.pop_back();
        size_t t=line.find(L'\t');if(t==std::wstring::npos)continue;
        auto id=line.substr(0,t);if(!ValidMonitorId(id))continue;
        int values[4]={};bool good=true;
        for(int j=0;j<4;++j) {
            const size_t next=line.find(L'\t',t+1);
            if((j<3)==(next==std::wstring::npos)){good=false;break;}
            if(!PlacementNumber(line.substr(t+1,next==std::wstring::npos?next:next-t-1),values[j])){good=false;break;}
            t=next;
        }
        if(!good)continue;
        MonitorIsland p;
        for(int j=0;j<2;++j){p.width[j]=PlacementWidth(values[2*j]);p.position[j]=PlacementPosition(values[2*j+1]);}
        result[id]=p;
    }
    return result;
}

struct QuickShelfOrigin { int x=0,y=0; };
// Coordinates are physical screen pixels, including negative monitor origins.
// Width/height refer to the full surface before opening, so resizing during
// animation doesn't move the origin. A tiny work area is clamped safely.
inline QuickShelfOrigin PlaceQuickShelf(int left,int top,int right,int bottom,int pointerX,int pointerY,int width,int fullHeight,int gap=8) {
    const int maxX=(std::max)(left,right-width),maxY=(std::max)(top,bottom-fullHeight);
    const int below=pointerY+gap;
    const int y=below+fullHeight<=bottom?below:pointerY-fullHeight-gap;
    return {(std::clamp)(pointerX-width/2,left,maxX),(std::clamp)(y,top,maxY)};
}
}
