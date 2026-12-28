#include "../src/lyric_preload.h"
#include "../src/browser_song_policy.h"
#include <cassert>
int main(){
    using cove::BrowserSongTitle;
    assert(BrowserSongTitle(L"Original Track",L"Fixture Artist",180,true)==L"Original Track");
    assert(cove::BrowserAlbumEvidence(L"Fixture album",L"Fixture Artist"));
    assert(!cove::BrowserAlbumEvidence(L"Fixture Artist",L"Fixture Artist"));
    assert(!cove::BrowserAlbumEvidence(L"Unknown album",L"Fixture Artist"));
    assert(BrowserSongTitle(L"Fixture Artist - Original Track (Official Music Video)",L"Fixture Artist",180,false)==L"Original Track");
    assert(BrowserSongTitle(L"Original Track",L"Fixture Artist - Topic",180,false)==L"Original Track");
    assert(BrowserSongTitle(L"Ordinary video",L"Fixture channel",180,false).empty());
    assert(BrowserSongTitle(L"A Song (Official Audio)",L"",180,false).empty());
    assert(BrowserSongTitle(L"Original Track",L"Fixture Artist",0,true).empty());
    assert(BrowserSongTitle(L"Original Track",L"Fixture Artist",7200,true).empty());
    cove::LyricPreload strict;
    assert(strict.Offer(true,true,L"strict-recording",1,true,false,100,true));
    assert(!strict.Offer(true,true,L"strict-recording",1,true,false,120000,true));
    assert(!strict.Offer(true,true,L"changed-key",1,true,false,130000,true));
    assert(strict.Offer(true,true,L"new-recording",2,true,false,130100,true));
    assert(cove::LyricDiskForm(false,false)==2 && cove::LyricDiskForm(false,true)==2);
    assert(cove::LyricDiskForm(true,true)==2 && cove::LyricDiskForm(true,false)==4);
    assert(cove::LyricMissObsolete(true,false,2) && cove::LyricMissObsolete(true,false,0));
    assert(cove::LyricMissObsolete(true,false,3)&&!cove::LyricMissObsolete(true,false,4) && !cove::LyricMissObsolete(true,true,0));
    assert(!cove::LyricMissObsolete(false,false,2) && !cove::LyricMissObsolete(false,true,1));
    assert(cove::LyricDocumentMayReplace(true,true,false,false,false,true,false,false));
    assert(!cove::LyricDocumentMayReplace(true,true,true,false,false,true,false,false));
    assert(!cove::LyricDocumentMayReplace(false,false,false,false,false,true,false,false));
    assert(cove::LyricDocumentMayReplace(true,false,false,true,true,false,false,false));
    assert(!cove::LyricDocumentMayReplace(true,true,false,true,false,false,false,false));
    std::array<std::array<bool,3>,3> agreement{};
    assert(cove::AstraeusLyricChoice({false,false,false},{false,false,false},agreement)==-1);
    assert(cove::AstraeusLyricChoice({true,false,false},{false,false,false},agreement)==0);
    assert(cove::AstraeusLyricChoice({true,true,false},{false,true,false},agreement)==1);
    assert(cove::AstraeusLyricChoice({true,true,false},{false,false,false},agreement)==0);
    agreement[0][2]=agreement[2][0]=true;
    assert(cove::AstraeusLyricChoice({true,true,true},{false,true,true},agreement)==2);
    cove::LyricPreload g;
    assert(!g.Offer(true,true,L"A0",1,false,false,100));
    assert(!g.Offer(true,true,L"A0",1,false,false,1599));
    assert(g.Offer(true,true,L"A0",1,false,false,1600));
    assert(!g.Offer(true,true,L"A0",1,false,false,1601));
    assert(g.Offer(true,true,L"A180",1,true,false,1700));
    assert(!g.Offer(true,true,L"A180",1,true,false,2000));
    assert(g.Offer(true,true,L"B150",2,true,false,2010));
    assert(!g.Offer(true,true,L"C0",3,false,false,2020));
    assert(!g.Offer(true,true,L"D0",4,false,false,2500));
    assert(!g.Offer(true,true,L"D0",4,false,false,3999));
    assert(g.Offer(true,true,L"D0",4,false,false,4000));
    assert(!g.Offer(true,true,L"D0",4,false,false,19999));
    assert(g.Offer(true,true,L"D0",4,false,false,20000));
    assert(!g.Offer(false,true,L"Private",5,true,false,20001));
    assert(!g.Offer(true,false,L"Nonmusic",6,true,false,20002));
    assert(!g.Offer(true,true,L"Cached",7,true,true,20003));
    assert(g.Offer(true,true,L"Fresh",8,true,false,20004));
    assert(!g.Offer(true,true,L"Jitter1",8,true,false,20005));
    assert(!g.Offer(true,true,L"Jitter2",8,true,false,20010));
    assert(!g.Offer(true,true,L"Jitter2",8,true,false,20359));
    assert(g.Offer(true,true,L"Jitter2",8,true,false,20360));
    cove::LyricRecording r;
    r.Observe(1,L"source-A",L"Original",L"Artist",L"",0.);
    assert(r.seconds==0.);
    r.Observe(1,L"source-A",L"Original",L"Artist",L"",120.);
    assert(r.seconds==120.);
    r.Observe(1,L"source-A",L"Original",L"Artist",L"",121.5);
    assert(r.seconds==120.);
    r.Observe(1,L"source-A",L"Original",L"Artist",L"",0.);
    assert(r.seconds==120.);
    // Richer metadata can rescue a missed lookup but cannot blank a valid doc.
    r.Observe(1,L"source-A",L"Original",L"Artist",L"Studio",121.,true);
    assert(r.album.empty()&&r.observedAlbum==L"Studio"&&r.seconds==120.);
    r.Observe(1,L"source-A",L"Original",L"Artist",L"Live",121.,true);
    assert(r.album==L"Live"&&r.seconds==121.);
    r.Observe(1,L"source-A",L"Original",L"Artist",L"Live",130.);
    assert(r.seconds==130.);
    r.Observe(2,L"source-A",L"Original",L"Artist",L"Live",131.);
    assert(r.seconds==131.);
    r.Observe(2,L"source-B",L"Original",L"Artist",L"Live",130.);
    assert(r.seconds==130.);
    r.Observe(2,L"source-B",L"Other",L"Artist",L"",0.);
    assert(r.title==L"Other"&&r.seconds==0.);
    r.Observe(2,L"source-B",L"Other",L"Artist",L"",120.);
    r.Observe(2,L"source-B",L"Other",L"Artist",L"Studio",120.);
    assert(r.album==L"Studio");
    assert(cove::LyricSuperseded(true,L"A",L"B"));
    assert(cove::LyricSuperseded(true,L"B",L"C"));
    assert(cove::LyricSuperseded(true,L"A",L""));
    assert(!cove::LyricSuperseded(true,L"C",L"C"));
    assert(!cove::LyricSuperseded(false,L"A",L"C")); // explicit choice or retry
    assert(!cove::LyricSuperseded(true,L"",L"C"));
    assert(!cove::LyricNegativeExpired(true,false,true,100,103));
    assert(cove::LyricNegativeExpired(true,false,true,100,104));
    assert(!cove::LyricNegativeExpired(true,true,true,100,200)); // intentionally hidden
    assert(!cove::LyricNegativeExpired(false,false,true,100,200)); // pending
    assert(!cove::LyricNegativeExpired(true,false,false,100,200)); // good cached lyrics
    // Multiple new identities arrive before the final duration, but no old
    // recording's document or request can become the final song's timeline.
    cove::LyricRecording rapid;
    cove::LyricPreload burst;
    rapid.Observe(21,L"selected",L"A",L"Artist",L"",0.);
    assert(!burst.Offer(true,true,L"A0",21,false,false,100));
    rapid.Observe(22,L"selected",L"B",L"Artist",L"",0.);
    assert(!burst.Offer(true,true,L"B0",22,false,false,200));
    rapid.Observe(23,L"selected",L"C",L"Artist",L"",0.);
    assert(!burst.Offer(true,true,L"C0",23,false,false,300));
    assert(!cove::LyricDocumentMayReplace(false,false,false,false,false,true,false,false));
    rapid.Observe(23,L"selected",L"C",L"Artist",L"",212.);
    assert(rapid.title==L"C"&&rapid.seconds==212.);
    assert(burst.Offer(true,true,L"C212",23,true,false,900)); // final duration bypasses unknown-duration grace
    assert(!burst.Offer(true,true,L"C212",23,true,false,1000));
    assert(cove::LyricDocumentMayReplace(true,false,false,false,false,true,false,false));
    assert(cove::LyricFailureWait(1)==15000);
    assert(cove::LyricFailureWait(2)==60000);
    assert(cove::LyricFailureWait(3)==240000);
    assert(cove::LyricFailureWait(4)==960000);
    assert(cove::LyricFailureWait(5)==3840000);
    assert(cove::LyricFailureWait(100)==3840000);
}
