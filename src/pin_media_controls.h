#pragma once
#include <initializer_list>

namespace cove {
enum class PinMediaAction{None,Previous,Toggle,Next};
inline constexpr float kPinMediaButtonSize=22.f,kPinMediaControlY=38.f;
inline constexpr float PinMediaCenter(float width,PinMediaAction action,bool mirrored=false){
    // Left edge moves the transport group inward but preserves conventional
    // previous / play / next order (do not mirror directional semantics).
    if(mirrored)return action==PinMediaAction::Previous?42.f:action==PinMediaAction::Toggle?66.f:90.f;
    return width-(action==PinMediaAction::Previous?90.f:action==PinMediaAction::Toggle?66.f:42.f);
}
inline constexpr float PinMediaTextRight(float width){return width-104.f;}
struct PinPanelLayout {
    float width;
    bool mirrored;
    constexpr float Center(float x)const{return mirrored?width-x:x;}
    constexpr float Left(float x,float w)const{return mirrored?width-x-w:x;}
    constexpr float TextLeft(bool media,bool control)const{
        return mirrored?(media?104.f:control?88.f:57.f):68.f;
    }
    constexpr float TextRight(bool media,bool control)const{
        return mirrored?width-68.f:media?PinMediaTextRight(width):control?width-88.f:width-57.f;
    }
};
enum class PinAction {None,Close,Dock,Toggle,Secondary,Previous,Next};
inline constexpr bool PinWithin(float x,float y,float cx,float cy,float size){
    return x>=cx-size*.5f&&x<cx+size*.5f&&y>=cy-size*.5f&&y<cy+size*.5f;
}
inline constexpr PinMediaAction PinMediaHit(float width,float x,float y,bool mirrored=false){
    if(y<kPinMediaControlY-kPinMediaButtonSize*.5f||y>=kPinMediaControlY+kPinMediaButtonSize*.5f)return PinMediaAction::None;
    for(auto action:{PinMediaAction::Previous,PinMediaAction::Toggle,PinMediaAction::Next}){
        const float center=PinMediaCenter(width,action,mirrored);
        if(x>=center-kPinMediaButtonSize*.5f&&x<center+kPinMediaButtonSize*.5f)return action;
    }
    return PinMediaAction::None;
}
inline constexpr PinAction PinControlHit(PinPanelLayout layout,float x,float y,bool media,bool control,bool secondary){
    if(PinWithin(x,y,layout.Center(layout.width-12.f),12.f,24.f))return PinAction::Close;
    if(PinWithin(x,y,layout.Center(layout.width-36.f),12.f,24.f))return PinAction::Dock;
    if(media){
        switch(PinMediaHit(layout.width,x,y,layout.mirrored)){
        case PinMediaAction::Previous:return PinAction::Previous;
        case PinMediaAction::Toggle:return PinAction::Toggle;
        case PinMediaAction::Next:return PinAction::Next;
        default:return PinAction::None;
        }
    }
    if(control&&PinWithin(x,y,layout.Center(layout.width-68.f),35.f,24.f))return PinAction::Toggle;
    if(control&&secondary&&PinWithin(x,y,layout.Center(layout.width-39.f),35.f,24.f))return PinAction::Secondary;
    return PinAction::None;
}
inline constexpr bool PinMediaEnabled(PinMediaAction action,bool hasTrack,bool canPrev,bool canNext){
    return hasTrack&&(action==PinMediaAction::Toggle||(action==PinMediaAction::Previous&&canPrev)||(action==PinMediaAction::Next&&canNext));
}
template<class Media> bool DispatchPinMedia(Media& media,PinMediaAction action,bool hasTrack,bool canPrev,bool canNext){
    if(!PinMediaEnabled(action,hasTrack,canPrev,canNext))return false;
    switch(action){
    case PinMediaAction::Previous:media.Previous();break;
    case PinMediaAction::Toggle:media.TogglePlay();break;
    case PinMediaAction::Next:media.Next();break;
    default:return false;
    }
    return true;
}
}
