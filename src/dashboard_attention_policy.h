#pragma once
#include <cstdint>

namespace cove::attention {
// A platform-neutral policy, NOT a sampler. The caller supplies actual
// independently valid, monotonic source observations. Zero time means absent.
enum class Band { Unknown, Normal, Watch, Bad };
enum class Status { Unknown, Clear, Alert };
struct Timing {
    std::uint64_t maxAgeMs, maxGapMs, enterMs, clearMs;
    unsigned enterSamples=2, clearSamples=2;
};
struct Debounced {
    Status state=Status::Unknown;
    Band pending=Band::Unknown;
    std::uint64_t lastSample=0, since=0;
    unsigned count=0;

    void Reset() { *this={}; }
    Status Observe(Band band, std::uint64_t sampleAt, std::uint64_t now, Timing timing) {
        // Unknown/future/stale source is not "all clear" and cannot sustain a
        // previous warning. Suspend/reset on hidden tile, time rollback or
        // source gap. Reopening must obtain a fresh observation.
        if(band==Band::Unknown || !sampleAt || sampleAt>now || now-sampleAt>timing.maxAgeMs) {
            Reset();return state;
        }
        if(lastSample && (sampleAt<lastSample || sampleAt-lastSample>timing.maxGapMs))Reset();
        if(sampleAt==lastSample)return state; // render/tick duplicates never advance hysteresis
        lastSample=sampleAt;
        if(state==Status::Unknown)state=Status::Clear;
        const bool entering=state!=Status::Alert && band==Band::Bad;
        const bool clearing=state==Status::Alert && band==Band::Normal;
        if(!entering&&!clearing){pending=Band::Unknown;count=0;since=0;return state;}
        if(pending!=band){pending=band;count=1;since=sampleAt;}else ++count;
        if(entering && count>=timing.enterSamples && sampleAt-since>=timing.enterMs){
            state=Status::Alert;pending=Band::Unknown;count=0;since=0;
        }else if(clearing && count>=timing.clearSamples && sampleAt-since>=timing.clearMs){
            state=Status::Clear;pending=Band::Unknown;count=0;since=0;
        }
        return state;
    }
};

inline Band Memory(double usedFraction, bool valid) {
    if(!valid || !(usedFraction>=0 && usedFraction<=1))return Band::Unknown;
    return usedFraction>=.90?Band::Bad:usedFraction<=.85?Band::Normal:Band::Watch;
}
inline Band Storage(std::uint64_t free, std::uint64_t total, bool valid) {
    if(!valid || !total || free>total)return Band::Unknown;
    constexpr std::uint64_t gib=1024ull*1024*1024;
    const double fraction=static_cast<double>(free)/static_cast<double>(total);
    if(free<5*gib || (free<15*gib&&fraction<.05))return Band::Bad;
    if(free>=8*gib&&(free>=18*gib||fraction>=.07))return Band::Normal;
    return Band::Watch;
}
inline Band Battery(int percent, bool ac, bool acKnown, int low) {
    if(!acKnown || percent<0 || percent>100 || low<5 || low>50)return Band::Unknown;
    if(ac || percent>=low+5)return Band::Normal;
    return percent<=low?Band::Bad:Band::Watch;
}
inline constexpr Timing MemoryTiming{3500,3500,10000,5000,2,2};
inline constexpr Timing StorageTiming{65000,65000,0,0,1,1};
inline constexpr Timing BatteryTiming{65000,65000,0,0,1,1};

enum class Reading { Missing, Checking, Quiet, Warning };
inline Reading Read(const Debounced& value, std::uint64_t now, Timing timing) {
    if (!value.lastSample || now < value.lastSample || now-value.lastSample > timing.maxAgeMs ||
        value.state == Status::Unknown) return Reading::Missing;
    if (value.state == Status::Alert) return Reading::Warning;
    return value.pending == Band::Bad ? Reading::Checking : Reading::Quiet;
}
struct Summary {
    Debounced memory, storage, battery;
};
}
