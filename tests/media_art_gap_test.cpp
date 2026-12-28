#include "media_art_gap.h"
#include <cassert>
#include <cstdio>

int main(){
    assert(cove::UsableArtworkId(9,2,9,1)==0); // same ID, different recording: never new verified art
    assert(cove::UsableArtworkId(10,2,9,1)==10);
    assert(cove::UsableArtworkId(9,1,9,1)==9);
    assert(cove::UsableArtworkId(0,2,9,1)==0);
    cove::MediaArtGap gap;
    gap.Observe(1,false,true,true,50);
    assert(!gap.Pending(50)&&!gap.Carry(50));
    gap.Observe(2,true,false,true,100);
    assert(gap.Pending(100)&&gap.Carry(100)&&gap.Deadline()==900);
    gap.Observe(3,true,false,true,500);
    assert(gap.Pending(500)&&gap.Carry(500)&&gap.Deadline()==900);
    assert(!gap.Pending(900)&&!gap.Carry(900));
    gap.Observe(4,true,false,true,1000);
    assert(!gap.Pending(1000)); // no endless outgoing visual during rapid missing-art skips
    gap.Observe(4,true,true,true,1100);
    assert(!gap.Pending(1100));
    gap.Observe(5,true,false,true,1200);
    assert(gap.Carry(1200));
    gap.Observe(6,false,false,true,1300);
    assert(gap.Pending(1300)&&!gap.Carry(1300)); // different source, never old visual
    gap.Observe(6,true,false,false,1400);
    assert(!gap.Pending(1400)); // pause/close/reduced motion
    gap.Observe(0,true,false,false,1500);
    assert(!gap.Pending(1500));
    gap.Observe(7,false,false,true,1600);
    assert(gap.Pending(1600)&&!gap.Carry(1600));
    gap.Observe(7,true,true,true,1700);
    assert(!gap.Pending(1700)&&!gap.Carry(1700));
    gap.Observe(7,true,false,true,1800); // same recording can retract artwork
    assert(gap.Carry(1800)&&gap.Deadline()==2600);
    gap.Observe(7,true,false,true,2450);
    assert(gap.Carry(2450)&&gap.Deadline()==2600);
    gap.Observe(7,true,false,true,2601);
    assert(!gap.Pending(2601));
    gap.Observe(7,true,true,true,2700);
    assert(!gap.Pending(2700));
    puts("Media art gap: bounded rapid skips, independent source, arrival, pause and stop passed");
}
