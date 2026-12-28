#include "../src/pin_media_controls.h"
#include <cassert>
#include <cstdio>
struct MediaHost{
    int previous=0,play=0,next=0;
    void Previous(){++previous;}
    void TogglePlay(){++play;}
    void Next(){++next;}
};
int main(){
    using namespace cove;
    constexpr float width=284;
    static_assert(PinMediaTextRight(width)<=PinMediaCenter(width,PinMediaAction::Previous)-kPinMediaButtonSize*.5f-2);
    static_assert(PinMediaCenter(width,PinMediaAction::Previous)+kPinMediaButtonSize*.5f<PinMediaCenter(width,PinMediaAction::Toggle)-kPinMediaButtonSize*.5f);
    static_assert(PinMediaCenter(width,PinMediaAction::Toggle)+kPinMediaButtonSize*.5f<PinMediaCenter(width,PinMediaAction::Next)-kPinMediaButtonSize*.5f);
    static_assert(kPinMediaControlY-kPinMediaButtonSize*.5f>26.f);
    for(bool mirrored:{false,true}){
        const PinPanelLayout layout{width,mirrored};
        assert(layout.TextRight(false,true)>layout.TextLeft(false,true));
        assert(layout.TextRight(true,true)>layout.TextLeft(true,true));
        assert(PinControlHit(layout,layout.Center(width-68),35,false,true,true)==PinAction::Toggle);
        assert(PinControlHit(layout,layout.Center(width-39),35,false,true,true)==PinAction::Secondary);
        assert(PinControlHit(layout,layout.Center(width-39),35,false,true,false)==PinAction::None);
        assert(PinControlHit(layout,layout.Center(width-12),12,false,true,true)==PinAction::Close);
        assert(PinControlHit(layout,layout.Center(width-36),12,false,true,true)==PinAction::Dock);
        for(auto action:{PinMediaAction::Previous,PinMediaAction::Toggle,PinMediaAction::Next})
            assert(PinMediaHit(width,PinMediaCenter(width,action,mirrored),38,mirrored)==action);
        assert(PinMediaCenter(width,PinMediaAction::Previous,mirrored)<PinMediaCenter(width,PinMediaAction::Next,mirrored));
        const float prev=PinMediaCenter(width,PinMediaAction::Previous,mirrored),next=PinMediaCenter(width,PinMediaAction::Next,mirrored);
        if(mirrored){assert(next+kPinMediaButtonSize*.5f+2.f<=layout.TextLeft(true,true));}
        else{assert(layout.TextRight(true,true)+2.f<=prev-kPinMediaButtonSize*.5f);}
    }
    MediaHost host;
    for(auto action:{PinMediaAction::Previous,PinMediaAction::Toggle,PinMediaAction::Next}){
        auto hit=PinMediaHit(width,PinMediaCenter(width,action),kPinMediaControlY);
        assert(hit==action);assert(DispatchPinMedia(host,hit,true,true,true));
        assert(!DispatchPinMedia(host,hit,false,true,true));
        assert(PinMediaHit(width,PinMediaCenter(width,action),12.f)==PinMediaAction::None);
    }
    assert(!DispatchPinMedia(host,PinMediaAction::Previous,true,false,true));
    assert(!DispatchPinMedia(host,PinMediaAction::Next,true,true,false));
    assert(host.previous==1&&host.play==1&&host.next==1);
    puts("Floating music: non-overlapping narrow controls, actual previous/play/next host routing and unavailable gates passed");
}
