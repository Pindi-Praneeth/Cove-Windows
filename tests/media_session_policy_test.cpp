#include "../src/media_session_policy.h"
#include <cassert>
#include <cstdio>
#include <vector>
#include <map>
using namespace media_policy;

struct Session { int id; bool playing, identified, published, music; unsigned since; };
int pick(const std::vector<Session>& sessions,int pinned,int old) {
    if(pinned)for(const auto& s:sessions)if(s.id==pinned)return s.id;
    unsigned newest=0;int chosen=0;
    for(const auto& s:sessions)
        if(AutoCandidate(s.playing,s.identified,s.published)&&PreferAuto(s.since,false,s.published,newest,false,chosen==old,chosen!=0))
            newest=s.since,chosen=s.id;
    if(chosen)return chosen;
    return old;
}
int main(){
    std::map<int,int> known={{1,101},{2,102}}; // distinct sessions from one app
    const auto project=[](const auto& row){return row.second;};
    assert(FindSession(known,102,project)->first==2);
    assert(FindSession(known,101,project)->first==1);
    assert(FindSession(known,103,project)==known.end());
    known.erase(2); // closed tab, not silently the new same-provider tab
    assert(FindSession(known,102,project)==known.end());
    std::vector<Session> sessions={{1,true,true,true,false,10}}; // YouTube
    sessions.push_back({2,false,false,false,false,20}); // Aeri launches idle
    assert(pick(sessions,0,1)==1);
    sessions[1].playing=true; // temporarily claims playback before identifying track
    assert(pick(sessions,0,1)==1);
    assert(pick(sessions,2,1)==2); // explicit manual selection is never blocked
    sessions[1].identified=true;
    assert(pick(sessions,0,1)==2); // actual newer playing recording can take over
    sessions[1].playing=false;
    assert(pick(sessions,0,2)==1); // return to former playing recording (after existing hold)
    assert(KeepMetadata(true,true,true,true));
    assert(!KeepMetadata(false,true,true,true));
    assert(!KeepMetadata(true,false,true,true)); // actual metadata-change event => never stale
    assert(!KeepMetadata(true,true,false,true));
    assert(DeferUnidentifiedSwitch(true,true,false));
    assert(!DeferUnidentifiedSwitch(false,true,false));
    assert(!DeferUnidentifiedSwitch(true,false,false));
    assert(!DeferUnidentifiedSwitch(true,true,true));
    assert(!PreferAuto(10,false,false,10,false,true,true)); // tie keeps incumbent
    assert(PreferAuto(10,true,false,10,false,true,true)); // OS current breaks tie only
    assert(PreferAuto(11,false,false,10,true,true,true)); // real later playback wins
    assert(!PreferAuto(9,true,true,10,false,false,true)); // focus cannot override playback
    sessions={{3,true,true,true,true,10},{4,true,true,false,false,20}}; // same provider's distinct sessions
    assert(pick(sessions,0,3)==4);
    assert(pick(sessions,3,4)==3); // pin exact session, not shared provider
    assert(VerifiedArtworkRecording(true,true,true,true,2530000000LL,2531000000LL));
    assert(!VerifiedArtworkRecording(true,true,true,true,2530000000LL,2600000000LL));
    assert(!VerifiedArtworkRecording(true,true,true,true,2530000000LL,0));
    assert(!VerifiedArtworkRecording(true,true,true,false,2530000000LL,2530000000LL));
    assert(!VerifiedArtworkRecording(true,false,true,true,2530000000LL,2530000000LL));
    assert(!SeekAvailable(true,0)&&SeekAvailable(true,2530000000LL)&&!SeekAvailable(false,2530000000LL));
    assert(AcceptArtwork(true,true,false,true)); // return and provider reports same verified bytes
    assert(!AcceptArtwork(true,true,false,false)); // stale thumbnail on different recording
    assert(AcceptArtwork(true,true,true,false)); // same album can supply same cover, provider confirmed
    assert(AcceptArtwork(true,false,false,false)); // valid new artwork
    assert(!AcceptArtwork(false,false,false,false)); // no bytes stay placeholder
    // First transport attempt may await; retry only if the actual visible
    // session and recording remain the ones whose control was clicked.
    assert(CanDispatchCommand(true,true,11,11)); // same-owner retry
    assert(!CanDispatchCommand(true,false,11,11)); // provider changed while awaiting
    assert(!CanDispatchCommand(true,true,12,11)); // recording changed in same provider
    assert(!CanDispatchCommand(false,true,11,11)); // provider now unavailable
    assert(CanPublishArtwork(true,11,11,4,4,4,true));
    assert(!CanPublishArtwork(true,12,11,4,4,4,true));
    assert(!CanPublishArtwork(true,11,11,5,4,4,true));
    assert(CanPublishArtwork(true,11,11,5,5,4,true)); // confirmed same recording across harmless refresh
    assert(!CanPublishArtwork(true,11,12,5,5,4,true)); // still reject previous recording
    assert(!CanPublishArtwork(true,11,11,5,5,6,true)); // impossible future generation
    MetadataGap gap;
    assert(PartialIdentity(true,false,false,true));
    assert(PartialIdentity(false,true,true,true));
    assert(!PartialIdentity(false,false,true,true)); // positively identified different title
    assert(ReuseMissingArtist(true,true,true,2530000000LL,2531000000LL));
    assert(!ReuseMissingArtist(true,true,true,2530000000LL,0));
    assert(!ReuseMissingArtist(true,false,true,2530000000LL,2531000000LL));
    assert(!ReuseMissingArtist(false,true,true,2530000000LL,2531000000LL));
    assert(!ReuseMissingArtist(true,true,false,2530000000LL,2531000000LL));
    assert(gap.Observe(true,true,true,true,1000));
    assert(gap.Observe(true,true,true,true,2999));
    assert(!gap.Observe(true,true,true,true,3500)); // nonextending bound
    assert(!gap.Observe(true,true,true,false,3600)); // real stop
    assert(!gap.Observe(false,true,true,true,3700)); // another session
    assert(gap.Observe(true,true,true,true,3800));
    assert(!gap.Observe(true,true,false,true,3900)); // complete new metadata
    assert(gap.Observe(true,true,true,true,4000)); // new bounded gap
    assert(!gap.Observe(false,true,true,true,4001));
    NavigationRecovery recovery;
    assert(!recovery.Needs(100,true,true,false,false)); // no navigation: no extra retry
    recovery.Arm(100);
    assert(recovery.Needs(600,true,true,false,false));
    recovery.Arm(200);recovery.Arm(300); // rapid next/previous burst restarts the bounded window
    assert(recovery.Needs(2300,true,true,true,false)); // artwork/length ready, seek report still late
    assert(recovery.Needs(7000,true,true,false,false));
    assert(!recovery.Needs(8300,true,true,false,false)); // bounded from latest accepted skip
    recovery.Arm(10000);
    assert(!recovery.Needs(10500,false,true,false,false)); // selected different session
    assert(!recovery.Needs(10500,true,false,false,false)); // stopped
    assert(!recovery.Needs(10500,true,true,true,true)); // restored automatically
    recovery.Reset();
    assert(!recovery.Needs(10501,true,true,false,false));
    assert(!CanPublishArtwork(false,11,11,4,4,4,true));
    assert(!CanPublishArtwork(true,11,11,4,4,4,false));
    std::puts("media_session_policy: synthetic arbitration/blank metadata/art/generation fixtures PASS");
}
