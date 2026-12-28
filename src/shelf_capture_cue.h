#pragma once
#include <cstdint>
#include <vector>
namespace sys::shelfcue {
// Clipboard-only acceptance after a new ID has survived Trim. The epoch is
// invalidated on capture disable/re-enable; manual drops/programmatic adds
// have zero epoch. Never express success from Land's queued-work return.
inline bool Admits(uint64_t epoch,uint64_t activeEpoch) { return !epoch || epoch==activeEpoch; }
template<class Exists>
uint64_t Accepted(uint64_t captureEpoch,uint64_t currentEpoch,bool listening,
                  const std::vector<uint64_t>& newIds,Exists exists) {
    if(!captureEpoch||captureEpoch!=currentEpoch||!listening)return 0;
    for(uint64_t id:newIds)if(id&&exists(id))return id;
    return 0;
}
inline constexpr uint64_t kMotionMs=240,kCueMs=1050;
struct Phase{bool visible=false,animate=false;float progress=1;};
inline Phase Sample(uint64_t started,uint64_t now,bool reduced){
    if(!started||now<started||now-started>=kCueMs)return {};
    auto elapsed=now-started;
    return {true,!reduced&&elapsed<kMotionMs,reduced?1.f:elapsed<kMotionMs?static_cast<float>(elapsed)/static_cast<float>(kMotionMs):1.f};
}
inline bool Coalesced(uint64_t started,uint64_t now){return Sample(started,now,true).visible;}
}
