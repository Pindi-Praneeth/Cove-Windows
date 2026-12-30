#include "../src/shelf_capture_cue.h"
#include <cassert>
#include <iostream>
int main(){
 // Only an accepted, newly inserted and surviving card can signal a cue.
 const auto exists=[](uint64_t id){return id==42;};
 using sys::shelfcue::Accepted;
 using sys::shelfcue::Admits;
 assert(Admits(0,0)&&Admits(0,4)); // deliberate drop/add
 assert(Admits(3,3));
 assert(!Admits(3,0)&&!Admits(3,4)); // disable, disable/re-enable
 assert(!Admits(3,2));
 using sys::shelfcue::NewSequence;
 assert(!NewSequence(0,0)&&!NewSequence(12,12)); // absent data, pre-enable or paused clipboard
 assert(NewSequence(13,12)&&NewSequence(1,0xffffffffu)); // next sequence, including wrap
 using sys::shelfcue::InHistory;
 using sys::shelfcue::MergeCaptureOrigin;
 assert(InHistory(true,false)&&!InHistory(true,true)); // pin, note or collection promotes to Saved
 assert(!InHistory(false,false)&&!InHistory(false,true)); // explicit drops, legacy
 assert(MergeCaptureOrigin(true,true)&&!MergeCaptureOrigin(true,false));
 assert(!MergeCaptureOrigin(false,true)&&!MergeCaptureOrigin(false,false));
 assert(Accepted(3,3,true,{42},exists)==42);
 assert(Accepted(3,3,true,{0},exists)==0); // duplicate Push returns 0
 assert(Accepted(3,3,true,{7},exists)==0); // trimmed/deleted
 assert(Accepted(3,3,true,{},exists)==0); // failed/queued/ignored
 assert(Accepted(0,3,true,{42},exists)==0); // direct add/drop
 assert(Accepted(3,4,true,{42},exists)==0); // stale async capture epoch
 assert(Accepted(3,3,false,{42},exists)==0); // disabled
 assert(Accepted(3,3,true,{7,0,42},exists)==42);
 using sys::shelfcue::Sample;
 auto first=Sample(1000,1000,false);
 assert(first.visible&&first.animate&&first.progress==0.f);
 assert(Sample(1000,1100,false).animate);
 assert(Sample(1000,1240,false).visible&&!Sample(1000,1240,false).animate);
 assert(Sample(1000,1010,true).visible&&!Sample(1000,1010,true).animate);
 assert(!Sample(1000,2050,false).visible&&!Sample(1000,2050,false).animate);
 assert(!Sample(0,0,false).visible&&!Sample(1000,999,false).visible);
 assert(sys::shelfcue::Coalesced(1000,1200)&&!sys::shelfcue::Coalesced(1000,2050));
 std::cout << "Shelf capture acknowledgement and bounded cue release: PASS\n";
}
