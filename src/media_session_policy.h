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
