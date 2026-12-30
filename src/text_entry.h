#pragma once
#include "ui.h"
#include "find_edit.h"
#include "field_layout_policy.h"

namespace cove::text_entry {
// Every editable line uses the same hit test, selection, horizontal viewport
// and caret. Layout and glyphs are transient, never interned in Canvas caches.
inline void Draw(Ui& ui,const Theme& t,uint32_t id,D2D1_RECT_F clip,
    const std::wstring& displayed,FindEdit& edit,bool active,const std::wstring& hint={},
    Weight weight=Weight::Regular,float size=13.f,Color ink={0,0,0,0}){
    ui.MarkText(id);
    if(Width(clip)<=1||Height(clip)<=1)return;
    auto& c=ui.C();if(ink.a==0)ink=t.text;
    edit.Clamp(displayed);
    Microsoft::WRL::ComPtr<IDWriteTextLayout> layout;
    constexpr float room=32768.f;
    if(auto* fmt=gfx::TextFmt(weight,size,Align::Left);fmt&&!displayed.empty())
        gfx::DWrite()->CreateTextLayout(displayed.c_str(),static_cast<UINT32>(displayed.size()),fmt,room,Height(clip),&layout);
    if(layout&&!ui.Blocked()&&ui.IsActive(id)){
        auto locate=[&](float x,bool extend){
            BOOL after=false,inside=false;DWRITE_HIT_TEST_METRICS h{};
            if(SUCCEEDED(layout->HitTestPoint(x-clip.left+edit.offset,Height(clip)/2,&after,&inside,&h)))
                edit.Set(displayed,h.textPosition+(after?h.length:0),extend);
        };
        if(ui.In().pressed)locate(ui.In().pressPos.x,GetKeyState(VK_SHIFT)<0);
        if(!ui.In().pressed&&(ui.In().down||ui.In().released))locate(ui.In().mouse.x,true);
    }
    float x=0,y=0;DWRITE_HIT_TEST_METRICS pos{};DWRITE_TEXT_METRICS tm{};
    if(layout){
        layout->HitTestTextPosition(static_cast<UINT32>(edit.caret),FALSE,&x,&y,&pos);
        layout->GetMetrics(&tm);
    }
    const float visible=(std::max)(1.f,Width(clip)-3);
    edit.offset=std::clamp(edit.offset,(std::max)(0.f,x-visible),(std::max)(0.f,x));
    edit.offset=(std::min)(edit.offset,(std::max)(0.f,tm.widthIncludingTrailingWhitespace-visible));
    const float left=clip.left-edit.offset;
    c.PushClip(clip);
    if(active&&layout&&edit.Length()){
        UINT32 count=0;
        layout->HitTestTextRange(static_cast<UINT32>(edit.Start()),static_cast<UINT32>(edit.Length()),left,clip.top,nullptr,0,&count);
        // Selection runs are limited by field length; no persistent text/geometry.
        if(count&&count<=displayed.size()){
            std::vector<DWRITE_HIT_TEST_METRICS> runs(count);
            if(SUCCEEDED(layout->HitTestTextRange(static_cast<UINT32>(edit.Start()),static_cast<UINT32>(edit.Length()),left,clip.top,runs.data(),count,&count)))
                for(UINT32 i=0;i<count;++i)c.Fill(Rect(runs[i].left,runs[i].top+2,runs[i].width,(std::max)(1.f,runs[i].height-4)),2,t.accent.Alpha(.3f));
        }
    }
    if(displayed.empty())c.TextOnce(hint,clip,weight,size,t.textDim);
    else c.DrawTextOnce(layout.Get(),{left,clip.top},ink);
    if(active&&!ui.Blocked()){
        if(edit.blinkAt<0||ui.Now()<edit.blinkAt||ui.In().pressed)edit.blinkAt=ui.Now();
        const auto blink=ui.ReducedMotion()?cove::layout::CaretBlink{}:
            cove::layout::Blink(ui.Now(),edit.blinkAt,GetCaretBlinkTime());
        if(blink.nextMs)ui.CaretWakeIn(blink.nextMs);
        if(blink.show){
            const auto caret=cove::layout::TextCaret(Height(clip),pos.top,pos.height,size);
            const float cx=std::clamp(left+x+.5f,clip.left+.5f,clip.right-.5f);
            c.Line({cx,clip.top+caret.top},{cx,clip.top+caret.bottom},ink,1.f,false);
        }
    }else edit.blinkAt=-1;
    c.PopClip();
}
}
