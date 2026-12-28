#pragma once
#include <cstdint>
#include <string>
#include <cmath>
#include <array>
namespace cove {
// One observed, session-bound recording. Do not change the lookup identity
// for small duration rounding or a late album tag after a known-duration
// recording has settled. Never alias an unknown duration to a known one.
struct LyricRecording {
    uint64_t id=0;
    std::wstring source,title,artist,album,observedAlbum;
    double seconds=0;
    void Observe(uint64_t recording,const std::wstring& app,const std::wstring& name,
                 const std::wstring& singer,const std::wstring& collection,double duration,bool preserveBlankAlbum=false) {
        if(!std::isfinite(duration)||duration<=0||duration>=86400)duration=0;
        const bool same=recording&&id==recording&&source==app&&title==name&&artist==singer;
        const bool albumFits=observedAlbum==collection||observedAlbum.empty()||collection.empty();
        if(same&&albumFits&&seconds>0&&(duration==0||std::abs(seconds-duration)<=2.0)&&
           (!album.empty()||collection.empty()||preserveBlankAlbum)){
            if(!collection.empty())observedAlbum=collection;
            return;
        }
        id=recording;source=app;title=name;artist=singer;album=observedAlbum=collection;seconds=duration;
    }
    void Reset(){*this={};}
};

// UI-thread scheduler. The provider owns deduplication and exponential
// backoff; this only stabilizes missing-duration metadata and limits offers.
// No timers or threads are added.
// Form 2 positives and explicit choices (including "none") remain readable.
// Only definitive automatic misses from the previous matcher need a retry.
inline constexpr long long LyricDataForm = 2, LyricMissForm = 4;
inline constexpr long long LyricDiskForm(bool empty, bool chosen) {
    return empty && !chosen ? LyricMissForm : LyricDataForm;
}
inline constexpr bool LyricMissObsolete(bool empty, bool chosen, long long form) {
    return empty && !chosen && form < LyricMissForm;
}
inline bool LyricNegativeExpired(bool done,bool chosen,bool empty,long long day,long long now) {
    return done&&!chosen&&empty&&day<now-3;
}
// Astraeus 2.10.0 selection: word timing first, fallback to the line-timed
// first provider; if the other two agree against the pick, prefer their copy.
constexpr int AstraeusLyricChoice(const std::array<bool,3>& available,const std::array<bool,3>& worded,
    const std::array<std::array<bool,3>,3>& agree) {
    int pick=-1;
    for(int k:{1,2,0})if(pick<0&&available[k]&&worded[k])pick=k;
    for(int k:{0,1,2})if(pick<0&&available[k])pick=k;
    if(pick<0)return -1;
    const int one=(pick+1)%3,two=(pick+2)%3;
    if(available[one]&&available[two]&&agree[one][two]&&!agree[pick][one]&&!agree[pick][two])
        pick=worded[two]&&!worded[one]?two:one;
    return pick;
}
inline bool LyricSuperseded(bool automatic,const std::wstring& pending,const std::wstring& priority) {
    return automatic&&!pending.empty()&&pending!=priority;
}
// An exact-recording positive disk entry or matched provisional result remains
// visible during refresh. Other keys and empty interim docs never replace it.
inline constexpr bool LyricDocumentMayReplace(bool keyMatches,bool incomingInterim,bool incomingEmpty,
    bool hasCurrent,bool currentInterim,bool currentEmpty,bool chosen,bool offsetChanged) {
    return keyMatches&&(!incomingInterim||!incomingEmpty)&&
        (!hasCurrent||currentEmpty||(currentInterim&&!incomingInterim)||chosen||offsetChanged);
}
inline uint64_t LyricFailureWait(int tries) {
    const int step=tries<=1?0:tries>=5?4:tries-1;
    return uint64_t{15000}<<(2*step);
}
class LyricPreload {
public:
    bool Offer(bool enabled,bool eligible,const std::wstring& exact,uint64_t recording,
               bool durationKnown,bool cached,uint64_t now,bool once=false) {
        if(!enabled||!eligible||exact.empty()) {Reset();return false;}
        if(once&&recording==id&&asked)return false;
        if(exact!=key || recording!=id) {
            // Unknown→known gets priority immediately. Variations in an
            // already-known recording's metadata (duration jitter, late
            // album tags) need a short settled interval before lookup.
            settle=recording==id&&!key.empty()&&lastKnown&&durationKnown?350:0;
            key=exact;id=recording;since=now;last=0;asked=false;
        }
        lastKnown=durationKnown;
        if(cached)return false;
        if(now-since<(durationKnown?settle:1500))return false;
        if(asked&&now-last<16000)return false;
        asked=true;last=now;return true;
    }
    void Reset(){key.clear();id=since=last=settle=0;asked=lastKnown=false;}
private:
    std::wstring key;
    uint64_t id=0,since=0,last=0,settle=0;
    bool asked=false,lastKnown=false;
};
}
