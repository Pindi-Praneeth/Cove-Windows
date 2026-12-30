#include "render_idle_policy.h"
#include <cassert>

int main(){
    using namespace cove::idle_render;
    // Closed strip, including stale reveal/theme/page motion: no more
    // presents after the final clear; the compact pill is independent.
    assert(!DrawerContinues(false,true,false,true));
    assert(!DrawerContinues(false,false,true,true));
    assert(!RetryDrawerDevice(false));
    // A legacy visible small pill and real drawer remain fully responsive.
    assert(DrawerContinues(true,true,false,true));
    assert(DrawerContinues(true,false,true,true));
    assert(!DrawerContinues(true,false,false,true));
    assert(!DrawerContinues(true,false,true,false));
    assert(DrawerContinues(true,true,false,false));
    assert(RetryDrawerDevice(true));
    assert(TypingContinues(true,false)&&!TypingContinues(false,false));
    assert(!TypingContinues(true,true)&&!TypingContinues(false,true));
    assert(!DrawerContinues(true,TypingContinues(true,true),false,true));
    assert(DrawerContinues(true,TypingContinues(true,true),true,true));
}
