#pragma once
#include <cstdint>
#include <algorithm>

namespace media_policy {
template<class Range,class Session,class Project>
auto FindSession(Range& live,const Session& target,Project project){
    return std::find_if(live.begin(),live.end(),[&](const auto& row){return project(row)==target;});
}
// A session list/current-app event is not proof that an app has begun playback.
constexpr bool AutoCandidate(bool playing,bool identified,bool publishedIdentified) {
    return playing&&(identified||publishedIdentified);
}
constexpr bool PreferAuto(std::uint64_t since,bool current,bool incumbent,std::uint64_t newest,
    bool bestCurrent,bool bestIncumbent,bool found) {
    if(!found||since!=newest)return !found||since>newest;
    if(current!=bestCurrent)return current;
    return incumbent&&!bestIncumbent;
}
constexpr bool KeepMetadata(bool sameSession,bool noPropertiesChange,bool blank,bool previousIdentified) {
    return sameSession&&noPropertiesChange&&blank&&previousIdentified;
}
// Real providers emit empty metadata between asynchronous property/timeline updates.
// Keep only the same session's last accepted record for a short, non-extendable gap.
class MetadataGap {
    std::uint64_t start_=0;
public:
    static constexpr std::uint64_t HoldMs=2500;
    bool Observe(bool sameSession,bool previousIdentified,bool incomplete,bool active,std::uint64_t now) {
        if(!sameSession||!previousIdentified||!incomplete||!active){start_=0;return false;}
        if(!start_) start_=now?now:1;
        return now<start_||now-start_<HoldMs;
    }
    void Reset(){start_=0;}
};
constexpr bool PartialIdentity(bool emptyTitle,bool matchingTitle,bool missingArtist,bool oldArtist) {
    return emptyTitle || (matchingTitle&&missingArtist&&oldArtist);
}
constexpr bool ReuseMissingArtist(bool sameSession,bool sameTitle,bool albumCompatible,
    std::int64_t oldDuration,std::int64_t duration) {
    return sameSession&&sameTitle&&albumCompatible&&oldDuration>0&&duration>0&&
        (oldDuration>duration?oldDuration-duration:duration-oldDuration)<=20000000LL;
}
constexpr bool DeferUnidentifiedSwitch(bool automatic,bool incumbentPlaying,bool candidateIdentified) {
    return automatic&&incumbentPlaying&&!candidateIdentified;
}
// Recreated Windows sessions may report the same recording's thumbnail.
// This exception is for newly fetched bytes only, never for commands or
// copying the old cover to a different recording.
constexpr bool VerifiedArtworkRecording(bool app,bool title,bool artist,bool albumCompatible,
    std::int64_t firstDuration,std::int64_t secondDuration) {
    return app&&title&&artist&&albumCompatible&&firstDuration>0&&secondDuration>0&&
        (firstDuration>secondDuration?firstDuration-secondDuration:secondDuration-firstDuration)<=20000000LL;
}
constexpr bool SeekAvailable(bool advertised,std::int64_t duration){return advertised&&duration>0;}
constexpr std::int64_t SeekTarget(std::int64_t start,std::int64_t duration,std::int64_t relative){
    return duration>0?start+std::clamp<std::int64_t>(relative,0,duration):start;
}
// Providers can raise TimelinePropertiesChanged before MediaPropertiesChanged.
// A fresh near-start report, with a changed length or a clear rewind from the
// previous timeline, can belong to the incoming recording. Keep just this
// bounded evidence. A mere repeat of an old signature is never a handoff.
class TimelineLead {
    std::uint64_t signature_=0, at_=0;
public:
    static constexpr std::uint64_t WindowMs=2500;
    void Observe(std::uint64_t signature,std::uint64_t priorSignature,std::uint64_t at,
                 std::int64_t duration,std::int64_t position,
                 std::int64_t oldDuration,std::int64_t oldPosition) {
        if(!signature||signature==priorSignature||duration<=0)return;
        constexpr std::int64_t nearStart=50000000LL, rewind=30000000LL;
        if(oldDuration>0&&position>=0&&position<=nearStart&&
           (duration!=oldDuration||oldPosition>position+rewind)){
            signature_=signature;at_=at;
        }else Reset();
    }
    bool Matches(std::uint64_t signature,std::uint64_t now) const {
        return signature!=0&&signature==signature_&&now>=at_&&now-at_<WindowMs;
    }
    void Reset(){signature_=0;at_=0;}
};
// On real metadata change, a report already assigned to the prior recording
// is stale unless a fresh transition-shaped event led the metadata.
constexpr bool RejectTimeline(std::uint64_t incoming,std::uint64_t previous,
                              std::uint64_t rejected,bool sameSession,bool sameRecording,
                              bool ledMetadata){
    if(!incoming||!sameSession)return false;
    return (incoming==rejected)||(!sameRecording&&incoming==previous&&!ledMetadata);
}
// A navigation burst is not proof that a fresh timeline arrived. Retry the
// selected transport for a bounded interval, even when its artwork is ready.
// This never grants seek capability, invents time or sends playback commands.
class NavigationRecovery {
    std::uint64_t armedAt_=0;
    bool armed_=false;
public:
    static constexpr std::uint64_t WindowMs=8000;
    void Arm(std::uint64_t now){armedAt_=now;armed_=true;}
    void Reset(){armedAt_=0;armed_=false;}
    bool Needs(std::uint64_t now,bool sameSource,bool active,bool knownDuration,bool canSeek) const {
        return armed_&&sameSource&&active&&now>=armedAt_&&now-armedAt_<WindowMs&&(!knownDuration||!canSeek);
    }
};
constexpr bool AcceptArtwork(bool valid,bool sameBytes,bool sharedAlbum,bool sameVerifiedRecording) {
    return valid&&(!sameBytes||sharedAlbum||sameVerifiedRecording);
}
constexpr bool CanDispatchCommand(bool available,bool sameSession,std::uint64_t recording,std::uint64_t requestedRecording) {
    return available&&sameSession&&recording==requestedRecording;
}
constexpr bool CanPublishArtwork(bool has,std::uint64_t recording,std::uint64_t requestedRecording,
    std::uint64_t currentGeneration,std::uint64_t publishedGeneration,std::uint64_t requestedGeneration,bool valid) {
    return has&&valid&&recording==requestedRecording&&currentGeneration==publishedGeneration&&
        requestedGeneration<=publishedGeneration;
}
}
