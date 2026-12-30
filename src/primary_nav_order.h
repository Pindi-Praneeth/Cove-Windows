#pragma once
#include <algorithm>
#include <cmath>
#include <vector>
namespace cove::primary_nav {
inline constexpr double kCueSeconds=.65,kHoldSeconds=.45;
inline constexpr float kDragThreshold=9.f;
enum class HoldResult { None, Pending, Enter };
struct Hold {
    int id=-1;double at=0;
    void Begin(int tab,double now){id=tab;at=now;}
    void Cancel(){id=-1;at=0;}
    HoldResult Advance(int tab,double now,bool down,bool active,float distance){
        if(id!=tab)return HoldResult::None;
        if(!down||!active||distance>=kDragThreshold||now<at){Cancel();return HoldResult::None;}
        if(now-at>=kHoldSeconds){Cancel();return HoldResult::Enter;}
        return HoldResult::Pending;
    }
};
// Relative to the fixed center region; separate search and launch silhouettes.
struct CommandGeometry {
    float findW,launchW,findH,launchH,findOffset,launchOffset;
    bool findLabel,launchLabel;
};
inline constexpr CommandGeometry Commands(bool slim,bool launch,float height) {
    const float available=std::max(0.f,height-4.f);
    const float fh=std::min(32.f,available);
    const float lh=std::min(slim?32.f:36.f,available);
    if(!launch)return {slim?32.f:102.f,0.f,fh,0.f,0.f,0.f,!slim&&fh>=24.f,false};
    const float fw=slim?30.f:74.f,lw=slim?30.f:44.f,gap=4.f;
    return {fw,lw,fh,lh,-(lw+gap)/2.f,(fw+gap)/2.f,!slim&&fh>=24.f,!slim&&lh>=34.f};
}
inline bool CueActive(bool editing,bool reduced,double now,double start){
    return editing&&!reduced&&now>=start&&now-start<kCueSeconds;
}
inline float CueOffset(bool editing,bool reduced,double now,double start,int slot){
    if(!CueActive(editing,reduced,now,start))return 0.f;
    const double t=(now-start)/kCueSeconds;
    return static_cast<float>((slot%2?-1.:1.)*1.8*std::sin(t*12.566370614359172)*(1.-t));
}
// Retain exactly the six allowed tabs; never hide one or accept unknown/duplicate IDs.
inline std::vector<int> Normalize(const std::vector<int>& order,const std::vector<int>& defaults){
    std::vector<int> result;
    for(int id:order)
        if(std::find(defaults.begin(),defaults.end(),id)!=defaults.end()&&std::find(result.begin(),result.end(),id)==result.end())result.push_back(id);
    for(int id:defaults)if(std::find(result.begin(),result.end(),id)==result.end())result.push_back(id);
    return result;
}
inline bool Move(std::vector<int>& order,int from,int to){
    if(from<0||to<0||from==to||from>=static_cast<int>(order.size())||to>=static_cast<int>(order.size()))return false;
    const int id=order[static_cast<size_t>(from)];
    order.erase(order.begin()+from);order.insert(order.begin()+to,id);return true;
}
}