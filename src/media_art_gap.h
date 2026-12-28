#pragma once
#include <cstdint>

namespace cove {
// Cover IDs are allocated on verified artwork publication, never by the
// media provider. A reused nonzero ID on another recording is stale input.
inline uint64_t UsableArtworkId(uint64_t id,uint64_t recording,uint64_t acceptedId,uint64_t acceptedRecording){
    return id&&recording&&acceptedRecording&&id==acceptedId&&recording!=acceptedRecording?0:id;
}
class MediaArtGap {
    std::uint64_t recording_=0, deadline_=0;
    bool hadArt_=false, carry_=false;
public:
    static constexpr std::uint64_t WaitMs=800;
    void Observe(std::uint64_t recording,bool sameSource,bool art,bool eligible,std::uint64_t now) {
        if(!recording){recording_=deadline_=0;hadArt_=carry_=false;return;}
        if(recording!=recording_||!sameSource){
            const bool wasPending=Pending(now)&&sameSource;
            const bool keep=sameSource&&(hadArt_||(wasPending&&carry_));
            // A burst of skips without accepted new art never extends the
            // initial outgoing visual's lifetime.
            const bool stillGap=sameSource&&deadline_!=0;
            deadline_=eligible&&!art?(stillGap?deadline_:now+WaitMs):0;
            carry_=eligible&&!art&&keep;
            recording_=recording;hadArt_=false;
        }else if(!art&&eligible&&hadArt_){
            // A source can temporarily retract artwork without changing its
            // recording metadata. Treat this as one bounded pending gap.
            deadline_=now+WaitMs;carry_=true;hadArt_=false;
        }
        if(art){deadline_=0;carry_=false;hadArt_=true;}
        else if(!eligible){deadline_=0;carry_=false;hadArt_=false;}
    }
    bool Pending(std::uint64_t now) const {return deadline_!=0&&now<deadline_;}
    bool Carry(std::uint64_t now) const {return carry_&&Pending(now);}
    std::uint64_t Deadline() const {return deadline_;}
};
}
