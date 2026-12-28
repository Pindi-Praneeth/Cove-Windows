#include "completion.h"
#include <cassert>
int main(){
    using namespace finish;
    static_assert(Work(false,false) && !Work(true,false) && !Work(false,true));
    for(int mask=0;mask<16;++mask)
        assert(CanPeekCompletion((mask&1)!=0,(mask&2)!=0,(mask&4)!=0,(mask&8)!=0)==(mask==0));
    static_assert(CountdownEnding(true,false,30,600));
    static_assert(!CountdownEnding(true,false,45,60));
    static_assert(!CountdownEnding(true,false,0,600));
    static_assert(!CountdownEnding(true,true,30,600));
    static_assert(!CountdownEnding(false,false,30,600));
    Cue cue;
    cue.Begin(Kind::Focus,100,true);
    assert(cue.Frame(101,true,true,100,false).moving);
    assert(!cue.Frame(102,true,true,0,false).opacity && !cue.start);
    cue.Begin(Kind::Timer,55,true);
    assert(!cue.Frame(56,false,true,55,false).opacity);
    cue.Begin(Kind::Tour,100,false);
    auto calm=cue.Frame(200,false,true,100,true);
    assert(calm.opacity==1 && !calm.moving);
    assert(!cue.Frame(740,false,true,100,false).opacity && !cue.start);
    cue.Begin(Kind::Tour,201,false);
    assert(!cue.Frame(220,false,false,201,false).opacity);
    assert(!cue.Frame(230,false,true,201,false).opacity);
}
