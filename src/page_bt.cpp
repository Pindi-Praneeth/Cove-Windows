#include <algorithm>
#include <cmath>
#include <cwchar>
#include <cwctype>
#include "bt_orbit_layout.h"
#include "device_sheet_layout.h"
#include "bt_orbit_motion.h"

#include "anim.h"
#include "glyphs.h"
#include "page_sheet.h"

using namespace sheet;

namespace {


int IconOf(int kind) {
    switch (kind) {
    case sys::kBtAudio: return glyph::Headphones;
    case sys::kBtKeys: return glyph::Keys;
    case sys::kBtMouse: return glyph::Mouse;
    case sys::kBtPhone: return glyph::Phone;
    case sys::kBtPc: return glyph::Pc;
    case sys::kBtPad: return glyph::Pad;
    case sys::kBtWatch: return glyph::Watch;
    default: return glyph::Devices;
    }
}

bool Tab(Ui& ui, const Theme& t, const char* idName, const D2D1_RECT_F& r, const wchar_t* label, bool on) { // list header tab
    uint32_t id = Ui::Id(idName);
    Ui::Hit h = ui.Button(id, r);
    float lit = ui.Smooth(id, on ? 1.0f : 0, 14);
    float hover = ui.Smooth(id + 1, h.hover ? 1.0f : 0, 16);
    Canvas& c = ui.C();
    c.TextSp(label, {r.left + 4, r.top + 8, r.right, r.top + 22}, Weight::Medium, 10, t.textLow.Mix(t.text, 0.5f * hover).Mix(t.accent, lit), 1.4f);
    return h.clicked;
}

float TabW(const wchar_t* label) { // a tab label's drawn width, letter spacing included
    size_t n = std::wcslen(label);
    float w = n * 7.0f;
    ComPtr<IDWriteTextLayout> lay;
    DWRITE_TEXT_METRICS tm{};
    if (SUCCEEDED(gfx::DWrite()->CreateTextLayout(label, (UINT32)n, gfx::TextFmt(Weight::Medium, 10, Align::Left), 400, 20, &lay)) && SUCCEEDED(lay->GetMetrics(&tm)))
        w = tm.widthIncludingTrailingWhitespace;
    return w + 1.4f * (n - 1);
}

void TabLine(Ui& ui, const Theme& t, float top, float left, float width) { // one slim marker that glides to the active tab, as wide as its word
    float l = ui.Smooth(Ui::Id("bt.tabline", 0), left, 18), w = ui.Smooth(Ui::Id("bt.tabline", 1), width, 18);
    ui.C().Fill(Rect(l, top, w, 2), 1, t.accent);
}

void Badge(Ui& ui, const Theme& t, D2D1_POINT_2F o, float r, const sys::BtDev& d, bool busy, float lit, bool animate) {
    Canvas& c = ui.C();
    c.Dot(o, r, t.track.Mix(t.accent.Alpha(0.28f), lit));
    float ring = r + 4.5f;
    if (d.battery >= 0) { // the charge, drawn around the device itself
        Color col = d.battery <= 20 ? kDanger : t.accent;
        c.Ring(o, ring, t.track, 2.5f);
        if (d.battery > 0) c.Arc(o, ring, -kPi / 2, d.battery / 100.0f * 2 * kPi, col, 2.5f);
    }
    if (busy) { // connecting or pairing: a sweep runs around the icon
        const float a = animate ? static_cast<float>(std::fmod(ui.Now() * 1.4, 1.0)) * 2 * kPi : 0.f;
        c.Arc(o, ring, a - kPi / 2, kPi * 0.55f, t.accentHi, 2.5f);
        if(animate)ui.KeepAlive();
    }
    c.Icon(IconOf(d.kind), o, r * 1.12f, t.textDim.Mix(t.accentHi, lit), d.on);
}

std::wstring Charge(const sys::BtDev& d) { return d.battery >= 0 ? std::to_wstring(d.battery) + L"%" : L""; }

bool Busy(const sys::BtDev& d, uint64_t nowMs) { return cove::BtOrbitPending(d.pairing,d.until,nowMs,d.on,d.want); } // pending until state flips or deadline

enum class OrbitAction{None,Connect,Disconnect,Pair,Forget};
struct OrbitRequest{OrbitAction action=OrbitAction::None;std::wstring id;};
std::vector<std::wstring> WrapDeviceName(Canvas& c,const std::wstring& raw,float width){
    std::wstring rest=raw.empty()?L"Unnamed device":raw;
    for(auto& ch:rest)if(ch<32)ch=L' ';
    std::vector<std::wstring> lines;
    while(!rest.empty()){
        if(c.Measure(rest,Weight::Medium,11.5f)<=width){lines.push_back(rest);break;}
        size_t lo=1,hi=rest.size(),fit=1;
        while(lo<=hi){
            const size_t mid=lo+(hi-lo)/2;
            if(c.Measure(rest.substr(0,mid),Weight::Medium,11.5f)<=width){fit=mid;lo=mid+1;}
            else {if(mid==0)break;hi=mid-1;}
        }
        if(fit<rest.size()&&rest[fit-1]>=0xd800&&rest[fit-1]<=0xdbff){if(fit>1)--fit;else ++fit;}
        const auto space=rest.rfind(L' ',fit-1);
        const size_t used=space!=std::wstring::npos&&space>0?space:fit;
        lines.push_back(rest.substr(0,used));
        rest.erase(0,used);
        while(!rest.empty()&&rest.front()==L' ')rest.erase(0,1);
    }
    return lines;
}
const wchar_t* Doing(const sys::BtDev& d){
    if(d.pairing)return L"Pairing…";
    return d.want?L"Connecting…":L"Disconnecting…";
}
bool FullVisible(const D2D1_RECT_F& r,const D2D1_RECT_F& view){
    return r.left>=view.left&&r.right<=view.right&&r.top>=view.top&&r.bottom<=view.bottom;
}
bool Forget(PageCtx& p,uint32_t id,D2D1_POINT_2F fc,const D2D1_RECT_F& view,const sys::BtDev& d,bool busy){
    Ui& ui=p.ui;Canvas& c=ui.C();
    const auto fr=Rect(fc.x-15,fc.y-15,30,30);
    const bool live=!busy&&FullVisible(fr,view);
    float prog=0;
    const bool fire=live&&ui.Hold(id+4,fr,.8f,prog);
    if(live)ui.Name(L"Hold to unpair "+d.name);
    const bool hot=live&&Inside(fr,ui.In().mouse);
    if(hot)c.Dot(fc,15,kDanger.Alpha(.12f));
    c.Icon(glyph::Delete,fc,16,hot?kDanger:p.shell.textLow);
    if(prog>0)c.Arc(fc,14,-kPi/2,prog*2*kPi,kDanger,2);
    return fire;
}
void Orbit(PageCtx& p,const D2D1_RECT_F& area,bool live){
    auto& ui=p.ui;auto& c=ui.C();const auto& t=p.shell;auto& m=p.m;
    const auto ranked=[](const sys::BtDev* a,const sys::BtDev* b){
        const int ra=a->on?0:a->paired?1:2,rb=b->on?0:b->paired?1:2;
        if(ra!=rb)return ra<rb;
        const int name=_wcsicmp(a->name.c_str(),b->name.c_str());
        return name?name<0:a->id<b->id;
    };
    std::vector<const sys::BtDev*> ordered;
    for(const auto& d:m.btDevs)ordered.push_back(&d);
    std::sort(ordered.begin(),ordered.end(),ranked);
    std::vector<const sys::BtDev*> inner,outer;
    size_t paired=0;
    for(auto d:ordered){if(d->on)inner.push_back(d);else outer.push_back(d);if(d->paired&&!d->on)++paired;}
    const size_t available=outer.size()-paired;
    c.Text(std::to_wstring(inner.size())+L" connected · "+std::to_wstring(paired)+L" paired · "+std::to_wstring(available)+L" available",
        Rect(area.left+3,area.top,Width(area)-6,20),Weight::Medium,11,t.textDim);
    const auto body=D2D1_RECT_F{area.left,area.top+22,area.right,area.bottom};
    if(ordered.empty()){
        Empty(c,t,body,glyph::Bluetooth,m.btScan?L"Looking for devices":L"No devices yet",L"Use Add device to pair one");
        return;
    }
    if(Height(body)<113.f||Width(body)<100.f){
        Empty(c,t,body,glyph::Bluetooth,L"Orbit needs more room",L"Switch to List to browse devices");
        return;
    }
    // One shared inspection area, not a label around every glyph. A full
    // hover/focus name stays readable even when dozens of devices are nearby.
    const float detailH=cove::BtDetailHeight(Width(body));
    const auto detail=Rect(body.left,body.bottom-detailH,Width(body),detailH);
    const auto view=D2D1_RECT_F{body.left,body.top,body.right,detail.top-7.f};
    const float width=std::floor(Width(view)-14.f); // one scroll rail only when required
    const float height=std::floor(Height(view));
    // Counts/viewport determine geometry; battery, spinner, names, hover and
    // selection never rebuild the map. Ordering remains stable by rank/name/id.
    static cove::BtOrbitLayout layout;
    static float cachedW=-1,cachedH=-1;
    static size_t cachedInner=0,cachedOuter=0;
    if(cachedW!=width||cachedH!=height||cachedInner!=inner.size()||cachedOuter!=outer.size()){
        layout=cove::LayoutBtOrbit(width,height,inner.size(),outer.size());
        cachedW=width;cachedH=height;cachedInner=inner.size();cachedOuter=outer.size();
    }
    static float target=0,nameScroll=0;
    static int visit=-1;
    static std::wstring selectedId;
    static uint32_t priorFocus=0;
    static D2D1_POINT_2F previousMouse{};
    static bool preferFocus=false;
    static bool centerOnOpen=true;
    static cove::BtOrbitMotion motion;
    static bool hoverPause=false;
    static double lastOrbitFrame=-1;
    if(visit!=m.pageVisit){
        visit=m.pageVisit;target=0;nameScroll=0;selectedId.clear();priorFocus=0;preferFocus=false;centerOnOpen=true;motion={};hoverPause=false;
        ui.Snap(Ui::Id("bt.orbit.scroll"),0);ui.Snap(Ui::Id("bt.orbit.name"),0);
    }
    if(centerOnOpen){
        target=(std::max)(0.f,layout.coreY-height*.5f);
        ui.Snap(Ui::Id("bt.orbit.scroll"),target);centerOnOpen=false;
    }
    const bool scrolling=ui.In().wheel!=0;
    const float off=Scroll(ui,"bt.orbit.scroll",target,view,layout.height);
    const float top=view.top-off;
    const uint64_t now=GetTickCount64();
    const auto o=D2D1_POINT_2F{view.left+layout.coreX,top+layout.coreY};
    auto dev=[&](const cove::BtOrbitNode& n){return (n.inner?inner:outer)[n.index];};
    auto idFor=[](const sys::BtDev& d){return Ui::Id("bt.orb",Key(d.id));};
    // Keep the same phase across hover, inspection and resize. If a sheet
    // wasn't rendered for a while, resume gently rather than catching up.
    const bool motionAllowed=live&&!ui.Blocked()&&!m.InstantMotion()&&!theme::Contrast();
    if(lastOrbitFrame>=0&&ui.Now()-lastOrbitFrame>.5)motion.speed=0.f;
    lastOrbitFrame=ui.Now();
    const auto pointer=ui.In().mouse;
    const bool moved=pointer.x!=previousMouse.x||pointer.y!=previousMouse.y;
    if(moved||!Inside(view,pointer))hoverPause=false;
    if(!hoverPause&&Inside(view,pointer))for(const auto& n:layout.nodes){
        const auto shown=cove::OrbitAt(layout,n,motion.phase);
        const float hit=shown.HitRadius()+9.f;
        if(Inside(Rect(view.left+shown.x-hit,top+shown.y-hit,2*hit,2*hit),pointer)){hoverPause=true;break;}
    }
    const bool rail=layout.height>height+1.f&&pointer.x>=view.right-12.f&&Inside(view,pointer);
    const bool inspecting=hoverPause||Inside(detail,pointer);
    const bool badgeFocused=ui.Focused()!=0&&std::any_of(ordered.begin(),ordered.end(),
        [&](const auto* d){return idFor(*d)==ui.Focused();});
    const bool interacting=ui.Captured()||ui.In().pressed||ui.In().down||ui.In().released||scrolling||std::fabs(target-off)>.5f||rail||badgeFocused;
    if(motion.Step(motionAllowed,inspecting,interacting,ui.Dt()))ui.KeepAlive();

    OrbitRequest request;
    const sys::BtDev *hovered=nullptr,*focused=nullptr;
    ComPtr<ID2D1SolidColorBrush> guide;
    c.Target()->CreateSolidColorBrush(t.text.Alpha(.22f).D2D(),&guide);
    c.PushClip(view);
    if(guide)for(const auto& ring:layout.rings){
        c.Target()->DrawEllipse(D2D1::Ellipse(o,ring.rx,ring.ry),guide.Get(),ring.inner?1.5f:1.f);
    }
    for(const auto& node:layout.nodes){
        const auto n=cove::OrbitAt(layout,node,motion.phase);
        const auto* d=dev(n);
        if(n.inner||Busy(*d,now))c.Line(o,{view.left+n.x,top+n.y},t.accent.Alpha(n.inner?.31f:.14f),1.2f);
    }
    const float core=layout.coreR;
    c.Glow(o,core*1.8f,core*1.6f,t.accent.Alpha(.12f));
    c.FillV(Rect(o.x-core,o.y-core,2*core,2*core),core,t.accentHi,t.accent);
    c.Ring(o,core,Color{1,1,1,.20f},1);
    c.Icon(glyph::Bluetooth,o,core*.94f,t.onAccent,true);
    // On very crowded maps the badges cannot rotate without collision.
    // Animate the orbit guide instead, keeping every device a stable target.
    if(!layout.rotating&&motionAllowed&&!m.btScan){
        c.Arc(o,core+5.f,motion.phase-kPi/2,kPi*.45f,t.accentHi.Alpha(.7f),2.f);
    }
    if(m.btScan){ // actual discovery, not an invented idle animation
        const bool move=cove::BtOrbitAnimate(motionAllowed,true);
        const float a=move?static_cast<float>(std::fmod(ui.Now()*.8,1.0))*2*kPi:0.f;
        c.Arc(o,core-2.f,a-kPi/2,kPi*.7f,t.onAccent,1.8f);
        if(move)ui.KeepAlive();
    }
    for(const auto& node:layout.nodes){
        const auto n=cove::OrbitAt(layout,node,motion.phase);
        if(top+n.Bottom()<=view.top||top+n.Top()>=view.bottom)continue;
        const auto* d=dev(n);
        const auto at=D2D1_POINT_2F{view.left+n.x,top+n.y};
        const float hit=n.HitRadius();
        const auto hitR=Rect(at.x-hit,at.y-hit,2*hit,2*hit);
        const bool visible=FullVisible(hitR,view),busy=Busy(*d,now);
        const uint32_t id=idFor(*d);
        const auto h=visible&&!busy?ui.Button(id,hitR):Ui::Hit{};
        const wchar_t* action=d->on?L"Disconnect":d->paired?L"Connect":L"Pair";
        if(visible&&!busy)ui.Name(d->name.empty()?L"Unnamed device":d->name,action);
        const bool over=visible&&!ui.Blocked()&&(h.hover||(busy&&Inside(hitR,ui.In().mouse)));
        if(over)hovered=d;
        if(visible&&!busy&&ui.Focused()==id)focused=d;
        const bool lit=over||ui.Focused()==id||selectedId==d->id;
        if(lit)c.Dot(at,n.r+3.f,t.accent.Alpha(.14f));
        Badge(ui,t,at,n.r,*d,busy,d->on?1.f:lit?.65f:0.f,cove::BtOrbitAnimate(motionAllowed,busy&&visible));
        if(h.clicked)request={d->on?OrbitAction::Disconnect:d->paired?OrbitAction::Connect:OrbitAction::Pair,d->id};
    }
    c.PopClip();Fades(ui,t,"bt.orbit.scroll",view,off,layout.height);

    // Persist the inspected device so the pointer can move down to its
    // hold-to-unpair control. A keyboard-focused badge exposes the same name.
    const sys::BtDev* selected=nullptr;
    for(auto d:ordered)if(d->id==selectedId){selected=d;break;}
    const auto mouse=ui.In().mouse;
    const bool pointerMoved=mouse.x!=previousMouse.x||mouse.y!=previousMouse.y;
    const uint32_t currentFocus=ui.Focused();
    if(focused&&currentFocus!=priorFocus)preferFocus=true;
    if(pointerMoved&&hovered)preferFocus=false;
    if(preferFocus&&focused)selected=focused;
    else if(hovered)selected=hovered;
    else if(focused&&!Inside(detail,mouse))selected=focused;
    previousMouse=mouse;priorFocus=currentFocus;
    if(!selected)selected=ordered.front();
    if(selectedId!=selected->id){
        selectedId=selected->id;nameScroll=0;ui.Snap(Ui::Id("bt.orbit.name"),0);ui.Wake();
    }
    const bool busy=Busy(*selected,now);
    c.Fill(detail,12,t.card);
    c.Stroke(detail,12,t.hairTop.Alpha(.65f),1);
    const auto layoutDetail=cove::LayoutBtDetail(Width(detail),Height(detail),selected->paired);
    auto detailRect=[&](const cove::DeviceRect& r){return Rect(detail.left+r.x,detail.top+r.y,r.w,r.h);};
    const auto nameView=detailRect(layoutDetail.name);
    const float nameW=(std::max)(1.f,Width(nameView)-13.f);
    const auto lines=WrapDeviceName(c,selected->name,nameW);
    constexpr float lineH=17.f;
    const float nameContent=static_cast<float>(lines.size())*lineH;
    const float nameOff=Scroll(ui,"bt.orbit.name",nameScroll,nameView,nameContent);
    c.PushClip(nameView);
    for(size_t i=0;i<lines.size();++i){
        const float y=nameView.top+static_cast<float>(i)*lineH-nameOff;
        if(y+lineH>nameView.top&&y<nameView.bottom)c.Text(lines[i],Rect(nameView.left,y,nameW,lineH),Weight::Medium,11.5f,t.text);
    }
    c.PopClip();Fades(ui,t,"bt.orbit.name",nameView,nameOff,nameContent);
    std::wstring status=busy?Doing(*selected):selected->on?L"Connected":selected->paired?L"Paired":L"Available";
    if(selected->battery>=0)status+=L" · "+Charge(*selected);
    const auto actionRect=detailRect(layoutDetail.action);
    c.Text(status,detailRect(layoutDetail.status),Weight::Regular,10.5f,selected->on||busy?t.accentHi:t.textDim);
    const wchar_t* action=selected->on?L"Disconnect":selected->paired?L"Connect":L"Pair";
    const bool activeSpinner=cove::BtOrbitAnimate(motionAllowed,busy);
    if(activeSpinner)ui.KeepAlive();
    if(sheet::Act(ui,t,Ui::Id("bt.orb.action",Key(selectedId)),actionRect,busy?Doing(*selected):action,!selected->on,activeSpinner,!busy))
        request={selected->on?OrbitAction::Disconnect:selected->paired?OrbitAction::Connect:OrbitAction::Pair,selectedId};
    if(!busy)ui.Name(std::wstring(action)+L" "+(selected->name.empty()?L"Unnamed device":selected->name),status);
    const auto forgetRect=detailRect(layoutDetail.forget);
    if(selected->paired&&Forget(p,idFor(*selected),{(forgetRect.left+forgetRect.right)/2,(forgetRect.top+forgetRect.bottom)/2},detail,*selected,busy))
        request={OrbitAction::Forget,selectedId};
    // Apply at most one action after rendering: OnBt may replace btDevs.
    switch(request.action){
    case OrbitAction::Connect:m.bt.Connect(request.id,true);break;
    case OrbitAction::Disconnect:m.bt.Connect(request.id,false);break;
    case OrbitAction::Pair:m.bt.Pair(request.id);break;
    case OrbitAction::Forget:m.bt.Forget(request.id);break;
    default:return;
    }
    m.OnBt();
}

}

void DrawBtOrbit(PageCtx& p,const D2D1_RECT_F& view){Orbit(p,view,true);}

void DrawBt(PageCtx& p, float k) {
    Ui& ui = p.ui;
    Canvas& c = ui.C();
    const Theme& t = p.shell;
    Model& m = p.m;
    const D2D1_RECT_F& s = p.area;
    Frame frame = Begin(p, k, false);
    const auto l=cove::LayoutBtSheet(Width(s),Height(s));
    auto rect=[&](const cove::DeviceRect& r){return Rect(s.left+r.x,s.top+r.y,r.w,r.h);};
    auto at=[&](float x){return D2D1_POINT_2F{s.left+x,s.top+l.headerY};};
    bool on = m.radios.BtOn();
    int paired=0,conn=0;
    for(const auto& d:m.btDevs){if(d.paired)++paired;if(d.on)++conn;}
    const bool statusMotion=m.btOpen&&k>=.999f&&!ui.Blocked()&&!m.InstantMotion();
    c.Text(L"Bluetooth",rect(l.title),Weight::Semi,Width(s)<250.f?15.f:19.f,t.text);
    const std::wstring sub=!on?L"Turned off":std::to_wstring(conn)+L" connected  ·  "+std::to_wstring(paired)+L" paired";
    c.Text(sub,rect(l.summary),Weight::Light,12,t.textDim);
    if(w::Switch(ui,t,Ui::Id("bt.power"),at(l.switchX),on,m.radios.HasBt())){
        if(on)m.bt.Scan(false);
        m.radios.SetBt(!on);
    }
    if(m.radios.HasBt())ui.Name(L"Bluetooth power");
    if(w::IconBtn(ui,t,Ui::Id("bt.close"),at(l.closeX),30,glyph::Close,18))m.CloseBt();
    ui.Name(L"Close Bluetooth");
    if(w::IconBtn(ui,t,Ui::Id("bt.more"),at(l.settingsX),30,glyph::OpenNew,16)){
        p.wantClose=true;p.wantSettingsUri=L"ms-settings:bluetooth";
    }
    ui.Name(L"Open Windows Bluetooth settings");
    const auto devices=rect(l.devices),shared=rect(l.shared);
    if(Tab(ui,t,"bt.tab.dev",devices,L"DEVICES",!m.shareTab))m.shareTab=false;
    if(Tab(ui,t,"bt.tab.share",shared,L"SHARED AUDIO",m.shareTab)&&!m.shareTab){m.shareTab=true;m.OnShare();}
    static const float kDevW=TabW(L"DEVICES"),kShareW=TabW(L"SHARED AUDIO");
    TabLine(ui,t,devices.top+25,m.shareTab?shared.left+4:devices.left+4,m.shareTab?kShareW:kDevW);
    const auto pill=rect(l.action);
    if(m.shareTab){
        bool sharing=m.share.Active();
        if(ScanBtn(ui,t,"bt.stopshare",pill,false,sharing,glyph::Stop,sharing?L"Stop sharing":L"Not sharing",L"")){
            m.share.StopAll();m.OnShare();
        }
    }else if(ScanBtn(ui,t,"bt.add",pill,m.btScan,on,glyph::Add,L"Add device",L"Stop scanning",statusMotion)){
        m.bt.Scan(!m.btScan);m.OnBt();
    }
    static bool rows=true;
    if(!m.shareTab&&on){
        const auto mode=rect(l.mode);
        if(w::Chip(ui,t,Ui::Id("bt.view"),mode,rows?L"Orbit":L"List",false))rows=!rows;
        ui.Name(rows?L"Switch to orbit":L"Switch to list");
    }
    const auto view=rect(l.body);
    c.Line({view.left,view.top-3},{view.right,view.top-3},t.line,1,false);
    if (m.shareTab) {
        DrawShare(p, view); // plays what the main output plays on more devices
    } else if (!on) {
        Empty(c, t, view, glyph::BluetoothOff, L"Bluetooth is off", L"Turn it on to see your devices");
    } else if(rows){
        if(m.btDevs.empty()){Empty(c,t,view,glyph::Bluetooth,m.btScan?L"Looking for devices":L"No devices yet",L"Use Add device to pair one");End(p,frame);return;}
        auto ordered=m.btDevs;
        std::stable_sort(ordered.begin(),ordered.end(),[](const auto& a,const auto& b){
            auto rank=[](const auto& d){return d.on?0:d.paired?1:2;};
            return rank(a)!=rank(b)?rank(a)<rank(b):a.name<b.name;
        });
        static float target=0;
        const bool compactList=Width(view)<290.f;
        const float rowH=compactList?70.f:46.f;
        float content=ordered.size()*rowH;
        float off=sheet::Scroll(ui,"bt.list",target,view,content);
        float y=view.top-off;
        c.PushClip(view);
        for(const auto& d:ordered){
            if(y+rowH>view.top&&y<view.bottom){
                float mid=y+22;
                bool busy=Busy(d,GetTickCount64());
                c.Icon(IconOf(d.kind),{view.left+17,mid},21,d.on?t.accentHi:t.textDim);
                c.Text(d.name,Rect(view.left+38,y,Width(view)-(compactList?52.f:150.f),24),Weight::Medium,13,t.text);
                std::wstring status=busy?Doing(d):d.on?L"Connected":d.paired?L"Paired":L"Available";
                if(d.battery>=0)status+=L" · "+Charge(d);
                c.Text(status,Rect(view.left+38,y+22,Width(view)-(compactList?52.f:162.f),19),Weight::Regular,11,d.on?t.accentHi:t.textDim);
                auto action=Rect(view.right-118,y+(compactList?40.f:6.f),104,28.f);
                const auto visibility=cove::BtListButton(action.top,action.bottom,view.top,view.bottom);
                const bool shown=visibility==cove::BtListButtonVisibility::Full;
                const bool visible=visibility!=cove::BtListButtonVisibility::Hidden;
                const bool spinner=cove::BtOrbitAnimate(statusMotion,busy&&visible);
                if(spinner)ui.KeepAlive();
                if(visible&&sheet::Act(ui,t,Ui::Id("bt.item",Key(d.id)),action,busy?Doing(d):d.on?L"Disconnect":d.paired?L"Connect":L"Pair",!d.on,spinner,shown&&!busy)){
                    if(d.paired)m.bt.Connect(d.id,!d.on);else m.bt.Pair(d.id);
                    m.OnBt();
                }
                if(shown&&!busy)ui.Name(std::wstring(d.on?L"Disconnect ":d.paired?L"Connect ":L"Pair ")+d.name,status);
            }
            y+=rowH;
        }
        c.PopClip();sheet::Fades(ui,t,"bt.list",view,off,content);
    } else {
        Orbit(p,view,m.btOpen&&k>=.999f); // motion only on a fully open Orbit
    }

    if (ui.RClick(s)) m.CloseBt(); // right click again closes
    End(p, frame);
}
