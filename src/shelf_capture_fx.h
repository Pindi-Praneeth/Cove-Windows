#pragma once
#include <algorithm>
#include "gfx.h"
#include "theme.h"
#include "shelf_capture_cue.h"
#include "notice_policy.h"
// Quiet text-only confirmation. It uses the existing surface, never an
// icon, brand mark, window, popup, new hit target, or geometry change.
inline void DrawShelfCaptureCue(Canvas& c,const Theme& t,D2D1_POINT_2F centre,
                                float along,float depth,sys::shelfcue::Phase p){
    if(!p.visible||along<108.f||depth<14.f)return; // don't crowd a narrow owner
    const float h=(std::min)(depth-2.f,22.f);
    const float w=(std::min)(along-2.f,116.f);
    const auto box=Rect(centre.x-w/2,centre.y-h/2,w,h);
    // Glass cardHi is nearly white RGB at low alpha. Forcing that alpha to
    // one gave the white-on-white pill. Bake its tint over the matching veil.
    Color bg=theme::Contrast()?t.bg:sys::notice::CueSurface(t.veil,t.cardHi,t.track);
    bg.a=1.f;
    const Color ink=sys::notice::LegibleInk(bg,t.text);
    const float alpha=p.animate?.8f+.2f*p.progress:1.f;
    c.Fill(box,h*.5f,bg);
    c.Stroke(box,h*.5f,t.hairTop.Alpha(alpha),1.f);
    // Full-contrast text throughout the brief entry; only the edge settles.
    c.Text(L"Added to Shelf",box,Weight::Medium,10.5f,ink,Align::Center);
}
