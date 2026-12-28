#pragma once
#include <algorithm>
#include "gfx.h"
#include "theme.h"
#include "shelf_capture_cue.h"
// Quiet text-only confirmation. It uses the existing surface, never an
// icon, brand mark, window, popup, new hit target, or geometry change.
inline void DrawShelfCaptureCue(Canvas& c,const Theme& t,D2D1_POINT_2F centre,
                                float along,float depth,sys::shelfcue::Phase p){
    if(!p.visible||along<108.f||depth<14.f)return; // don't crowd a narrow owner
    const float h=(std::min)(depth-2.f,22.f);
    const float w=(std::min)(along-2.f,116.f);
    const auto box=Rect(centre.x-w/2,centre.y-h/2,w,h);
    Color bg=t.cardHi;bg.a=1.f;
    c.Fill(box,h*.5f,bg);
    c.Stroke(box,h*.5f,t.hairTop,1.f);
    const float alpha=p.animate?.8f+.2f*p.progress:1.f;
    c.Text(L"Added to Shelf",box,Weight::Medium,10.5f,t.text.Alpha(alpha),Align::Center);
}
