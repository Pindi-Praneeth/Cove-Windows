#include "primary_nav_order.h"
#include "find_landing_layout.h"
#include "text_entry.h"
#include "duration.h"
// Cove's desktop shell. The same views serve the top edge and the narrow side drawer.
#include "pages.h"
#include "anim.h"
#include "cove_landscape.h"
#include "now_tasks_layout.h"
#include "calendar_layout.h"
#include "weather_credit.h"
#include "cove.h"
#include "glyphs.h"
#include "cove_logic.h"
#include "find_results_layout.h"
#include "find_rank.h"
#include "find_web.h"
#include "launch_icon_art.h"
#include "launch_ai_marks.h"
#include "indexed_find_policy.h"
#include "find_icons.h"
#include "find_result_visual.h"
#include "cove_themes.h"
#include "report.h"
#include "page_sheet.h"
#include <ctime>
#include <cmath>
#include <cwctype>

void TodoList(PageCtx &, const D2D1_RECT_F &);
void QuickTodo(PageCtx &, const D2D1_RECT_F &);
void CovePlayer(PageCtx &, const D2D1_RECT_F &);
namespace cove {
using R = D2D1_RECT_F;
using S = std::wstring;
using M = Model;
void Scenes(PageCtx &);
// Scene requests run on the UI thread.
void SnapLayout(M &, bool);
static bool narrow(R r) { return Width(r) < 598; }
static float cy(R r) { return (r.top + r.bottom) * .5f; }
static void Rule(PageCtx &p, R r) { p.ui.C().Line({r.left, r.top}, {r.right, r.top}, p.shell.line, 1, false); }
static bool Row(PageCtx &p, int id, R r, int icon, const S &name, const S &sub = L"", bool on = false, const R* hitR = nullptr,ID2D1Bitmap* image=nullptr,bool imagePlate=false) {
    auto &c = p.ui.C();
    auto &t = p.shell;
    auto h = p.ui.Button(Ui::Id("cv.action", id), hitR ? *hitR : r);
    p.ui.Name(name, sub);
    float hot = p.ui.Smooth(Ui::Id("cv.hot", id), h.hover ? 1.f : 0, 19);
    if (hot > 0.005f || on)
        c.Fill(r, 8, t.accent.Alpha((on ? .11f : 0) + .08f * hot));
    if(image){
        const auto imageRect=Rect(r.left+7,cy(r)-11,22,22);
        if(imagePlate)c.Fill(imageRect,5,Color::Rgb(0xF2F2F2));
        c.Target()->DrawBitmap(image,imagePlate?Inset(imageRect,2.f,2.f):imageRect,1,D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
    }
    else w::MotionIcon(c,icon,{r.left+18,cy(r)},18,on?t.accentHi:t.textDim.Mix(t.accentHi,hot),on,id<800?w::IconCue(p.ui,icon,Ui::Id("cv.action",id),h.clicked):-1.f);
    float x = r.left + 36;
    const float boxH=Height(r);
    const bool two=!sub.empty()&&boxH>=35;
    const float nameH=20.f, noteH=16.f;
    const float top=cy(r)-(two?(nameH+noteH)/2:nameH/2);
    c.Text(name, Rect(x,top,r.right-x-6,nameH),Weight::Medium,boxH<43?12.5f:14.f,on?t.accentHi:t.text);
    if(two)c.Text(sub,Rect(x,top+nameH,r.right-x-6,noteH),Weight::Regular,boxH<43?10.5f:11.5f,t.textDim);
    return h.clicked;
}
static bool Chip(PageCtx &p, int id, R r, const S &label, bool on = false) {
    return w::Chip(p.ui, p.shell, Ui::Id("cv.chip", id), r, label, on);
}
static int Parent(int page) {
    switch (page) {
    case M::kPgMedia:
        return M::kPgHome;
    case M::kPgSystem:
    case M::kPgNetwork:
        return M::kPgControls;
    case M::kPgWidgets:
        return M::kPgClassic; // personal workspace is the Dashboard's other view
    case M::kPgTools:
    case M::kPgGames:
    case M::kPgCapture:
        return M::kPgLaunch;
    default:
        return page;
    }
}
namespace {
struct PrimaryDrag {Model* owner=nullptr;int id=-1;primary_nav::Hold hold;};
PrimaryDrag primaryDrag;
void BeginPrimaryDrag(PageCtx& p,int id,const D2D1_RECT_F& box){
    if(primaryDrag.owner!=&p.m){primaryDrag={};primaryDrag.owner=&p.m;}
    const auto& in=p.ui.In();
    const bool active=p.ui.IsActive(Ui::Id("cv.nav",id))&&Inside(box,in.pressPos);
    const float distance=std::hypot(in.mouse.x-in.pressPos.x,in.mouse.y-in.pressPos.y);
    if(!p.m.primaryReorder){
        if(in.pressed&&active)primaryDrag.hold.Begin(id,p.ui.Now());
        const auto hold=primaryDrag.hold.Advance(id,p.ui.Now(),in.down,active,distance);
        if(hold==primary_nav::HoldResult::Enter){
            p.m.primaryReorder=true;p.m.primaryReorderAt=p.ui.Now();
            p.ui.Wake();
        }else if(hold==primary_nav::HoldResult::Pending)p.ui.Wake(); // only during a finite held press
        return;
    }
    primaryDrag.hold.Cancel();
    if(primaryDrag.id<0&&in.down&&active&&distance>=primary_nav::kDragThreshold){
        primaryDrag.id=id;p.ui.Wake();
    }
}
bool PrimaryDragging(const Model& m){return primaryDrag.owner==&m&&primaryDrag.id>=0;}
float PrimaryCue(PageCtx& p,int i){
    auto& m=p.m;const bool reduced=m.InstantMotion()||p.ui.ReducedMotion()||m.HighContrast();
    if(primary_nav::CueActive(m.primaryReorder,reduced,p.ui.Now(),m.primaryReorderAt))p.ui.Wake();
    return primary_nav::CueOffset(m.primaryReorder,reduced,p.ui.Now(),m.primaryReorderAt,i);
}
void NavIcon(Canvas& c,int id,D2D1_POINT_2F at,float size,Color ink,const SYSTEMTIME& local,float phase=-1.f) {
    const float cue=icon_motion::Pulse(phase);
    const float u=size/24.f*(id==M::kPgHome?1.f+.10f*cue:1.f), w=1.8f*u;
    auto pt=[&](float x,float y){return D2D1_POINT_2F{at.x+x*u,at.y+y*u};};
    if(id==M::kPgHome){
        // Read the existing clock while rendering. No new animation or timer.
        c.Ring(at,9.5f*u,ink,w);
        constexpr double tau=6.283185307179586;
        const double minute=local.wMinute*tau/60.0;
        const double hour=(local.wHour%12+local.wMinute/60.0)*tau/12.0;
        c.Line(at,pt(static_cast<float>(std::sin(hour))*5.f,-static_cast<float>(std::cos(hour))*5.f),ink,w);
        c.Line(at,pt(static_cast<float>(std::sin(minute))*7.f,-static_cast<float>(std::cos(minute))*7.f),ink,w);
        c.Dot(at,1.05f*u,ink);
        return;
    }
    if(id==M::kPgToday&&local.wDay>=1&&local.wDay<=31){
        // Calendar face changes with the local date, never with seconds.
        c.Stroke(Rect(at.x-9.5f*u,at.y-8.f*u,19.f*u,18.f*u),2.5f*u,ink,w);
        for(float x:{-4.5f,4.5f})c.Line(pt(x,-10.f),pt(x,-6.f),ink,w);
        c.Line(pt(-9.f,-3.f),pt(9.f,-3.f),ink,w);
        static unsigned shown=0;
        static std::wstring number;
        if(shown!=local.wDay){shown=local.wDay;number=std::to_wstring(shown);}
        const auto cell=Rect(at.x-8.f*u,at.y-2.4f*u,16.f*u,10.6f*u);
        const float roll=icon_motion::DateRoll(phase);
        if(roll>0.f&&roll<1.f){
            // The same real date rolls out and back in, without changing the calendar.
            const float travel=Height(cell);
            auto a=cell,b=cell;
            a.top-=travel*roll;a.bottom-=travel*roll;
            b.top+=travel*(1.f-roll);b.bottom+=travel*(1.f-roll);
            c.Target()->PushAxisAlignedClip(cell,D2D1_ANTIALIAS_MODE_ALIASED);
            c.Text(number,a,Weight::Semi,10.f*u,ink,Align::Center);
            c.Text(number,b,Weight::Semi,10.f*u,ink,Align::Center);
            c.Target()->PopAxisAlignedClip();
        }else c.Text(number,cell,Weight::Semi,10.f*u,ink,Align::Center);
        return;
    }
    if(id==M::kPgControls){
        // Controls: three tracks, opposing thumb movements. The hitbox stays fixed.
        for(int i=0;i<3;++i){
            const float y=-6.f+6.f*i, knob=(i%2?-2.f:2.f)+(i%2?3.f:-3.f)*cue;
            c.Line(pt(-8.5f,y),pt(8.5f,y),ink,w*.75f);
            c.Dot(pt(knob,y),2.25f*u,ink);
        }
        return;
    }
    if(id==M::kPgClassic){
        // Dashboard: four little cards shuffle together, then settle into the grid.
        for(int i=0;i<4;++i){
            const float x=i%2?1.f:-9.f,y=i/2?1.f:-9.f;
            const float dx=(i%2?-1.f:1.f)*cue,dy=(i/2?-1.f:1.f)*cue;
            c.Stroke(Rect(at.x+(x+dx)*u,at.y+(y+dy)*u,8.f*u,8.f*u),1.3f*u,ink,w);
        }
        return;
    }
    w::MotionIcon(c,M::PageGlyph(id),at,size,ink,false,phase);
}
void PrimaryGrip(PageCtx& p,const D2D1_RECT_F& box){
    if(!p.m.primaryReorder||Width(box)<30.f||Height(box)<28.f)return;
    auto& c=p.ui.C();const auto ink=p.shell.accentHi;
    for(int y=0;y<3;++y)for(int x=0;x<2;++x)c.Dot({box.right-9.f+x*3.f,box.top+5.f+y*3.f},.9f,ink);
}
void FinishPrimaryDrag(PageCtx& p,const std::array<D2D1_RECT_F,6>& boxes,int& dest){
    if(!PrimaryDragging(p.m))return;
    const auto& in=p.ui.In();int target=-1;
    for(int i=0;i<6;++i)if(Inside(boxes[i],in.mouse)){target=i;break;}
    if(target>=0){
        const auto r=boxes[target];
        p.ui.C().Stroke(r,10,p.shell.accentHi,1.8f);
    }
    if(in.down){p.ui.Wake();return;}
    dest=-1; // releasing a drag must never open a page
    const int from=p.m.SlotOf(primaryDrag.id);
    primaryDrag.id=-1;
    if(in.released&&target>=0){auto order=p.m.pages;if(primary_nav::Move(order,from,target))p.m.SetPages(order);}
    p.ui.Wake();
}
}
int Header(PageCtx &p, int page,const D2D1_RECT_F* railArea,float railMix) {
    auto &c = p.ui.C();
    auto &m = p.m;
    auto &t = p.shell;
    R r = p.area;
    bool slim = narrow(r);
    const bool compact=Height(r)<46.f;
    SYSTEMTIME navTime{};GetLocalTime(&navTime);
    int dest = -1;
    float y = cy(r), x = r.left, right = r.right;
    if (m.contextualIsland) {
        bool sides = m.SideNavigation(Width(r)+28);
        const float mix=railArea?anim::SoftStep(railMix):(sides?1.f:0.f);
        // Six permanent destinations, three on each side of the command island.
        const auto& ids=m.pages; std::array<D2D1_RECT_F,6> primaryBounds{};
        const float gearW = slim ? 30.f : 44.f;
        const float centerW = slim ? (m.launchTab?68.f:34.f) : 126.f;
        const float groupW = (Width(r) - gearW - centerW) / 2;
        const float step = groupW / 3;
        auto active = Parent(page);
        if (page == M::kPgTools) active = m.toolTab == M::kTabTodo ? M::kPgToday : M::kPgHome;
        if (page == M::kPgLaunch) active = M::kPgControls;
        for (int i = 0; (railArea||!sides) && i < 6; ++i) {
            const int id = ids[i];
            float left = r.left + i % 3 * step + (i >= 3 ? groupW + centerW : 0);
            const float vpad=compact?2.f:5.f;
            auto box = Rect(left + 2, r.top + vpad, step - 4, Height(r) - 2*vpad);
            if(railArea&&mix>0.f){
                const auto side=Rect(i<3?railArea->left:railArea->right-SideRailInset+4,
                    railArea->top+5+(i%3)*60.f,SideRailInset-4,55.f);
                // Separate vertical travel from horizontal travel: the
                // buttons remain disjoint throughout the reversible path.
                const float down=anim::SoftStep(railMix*2.f),across=anim::SoftStep((railMix-.5f)*2.f);
                auto lerp=[](float a,float b,float t){return a+(b-a)*t;};
                box={lerp(box.left,side.left,across),lerp(box.top,side.top,down),
                    lerp(box.right,side.right,across),lerp(box.bottom,side.bottom,down)};
            }
            float mid = (box.left + box.right) / 2;
            const float iconY=cy(box);
            primaryBounds[i]=box;
            auto hit = p.ui.Button(Ui::Id("cv.nav", id), box);
            BeginPrimaryDrag(p,id,box);
            bool on = active == id;
            p.ui.Mark(Ui::Role::Toggle, on);
            p.ui.Name(M::PageName(id),m.primaryReorder?L"Drag or Ctrl+arrow to reorder":L"Press and hold to reorder");
            const bool activate=hit.clicked&&!PrimaryDragging(m)&&!m.primaryReorder;
            if(activate)dest=m.PrimaryTarget(id);
            const float phase=m.primaryReorder?-1.f:p.ui.IconPhase(Ui::Id("cv.nav",id),activate);
            if(hit.clicked&&m.primaryReorder)p.ui.FocusOn(Ui::Id("cv.nav",id));
            if (on || hit.hover) c.Fill(box, 11, on ? t.accent.Alpha(.14f) : t.card);
            const bool labels = (mix>.01f||!compact)&&Width(box)>=60.f;
            auto ink = on ? t.accentHi : t.textDim;
            const float textWidth=c.Measure(M::PageName(id),Weight::Medium,11.f);
            const bool inlineLabel=mix<=.01f&&compact&&textWidth+25.f<=Width(box)-4.f;
            if(inlineLabel){
                const float startX=mid-(textWidth+23.f)/2;
                NavIcon(c,id,{startX+9.f+PrimaryCue(p,i),iconY},18.f,ink,navTime,phase);
                c.Text(M::PageName(id),Rect(startX+23.f,iconY-10.f,textWidth+1.f,20.f),Weight::Medium,11.f,ink,Align::Center);
            }else{
                NavIcon(c,id,{mid+PrimaryCue(p,i),iconY-(labels?7.f:0.f)},compact?18.f:20.f,ink,navTime,phase);
                if (labels) c.Text(M::PageName(id), Rect(box.left+2, iconY+5.f, Width(box)-4.f, 16), Weight::Medium, mix>.01f?10.5f:11.f, ink, Align::Center);
            }
            PrimaryGrip(p,box);
            if (on) c.Fill(Rect(mid - 9, box.bottom - 3, 18, 2), 1.f, t.accent);
        }
        if(railArea||!sides)FinishPrimaryDrag(p,primaryBounds,dest);
        const float normalMid=r.left+groupW+centerW/2;
        float mid=normalMid+((r.left+r.right)/2-normalMid)*mix;
        if(mix>.001f)c.Text(M::PageName(page),Rect(r.left+4,y-13,groupW-12,26),Weight::Semi,17,t.text.Alpha(mix));
        if(railArea&&mix>.001f){
            c.Line({railArea->left+SideRailInset,railArea->top+8},{railArea->left+SideRailInset,railArea->bottom-8},t.line.Alpha(mix),1,false);
            c.Line({railArea->right-SideRailInset,railArea->top+8},{railArea->right-SideRailInset,railArea->bottom-8},t.line.Alpha(mix),1,false);
        }
        if(m.primaryReorder){
            c.Text(slim?L"Drag":L"Drag tabs",Rect(mid-centerW/2,y-12,centerW,24),Weight::Medium,slim?10.5f:13.f,t.accentHi,Align::Center);
            if(w::IconBtn(p.ui,t,Ui::Id("cv.h",1),{r.right-gearW/2,y},std::min(gearW-2,Height(r)-4.f),glyph::Check,compact?17.f:19.f)){
                m.primaryReorder=false;p.ui.Wake();
            }
            p.ui.Name(L"Done reordering tabs");return -1;
        }
        const auto cg=primary_nav::Commands(slim,m.launchTab!=0,Height(r));
        const float findMid=mid+cg.findOffset,linkMid=mid+cg.launchOffset;
        const auto command=Rect(findMid-cg.findW/2,y-cg.findH/2,cg.findW,cg.findH);
        const auto linkBox=Rect(linkMid-cg.launchW/2,y-cg.launchH/2,cg.launchW,cg.launchH);
        // Two complementary shapes, one consistent outline icon language. Keep
        // the brand accent tied to the active theme rather than hard-coded red.
        auto surface=[&](const R& box,float radius,bool selected,bool hover){
            c.Fill(box,radius,selected?t.accent.Alpha(.14f):t.cardHi.Mix(t.track,hover?.65f:.12f));
            c.Stroke(box,radius,selected?t.accent:t.hairTop,1.f);
        };
        auto hit=p.ui.Button(Ui::Id("cv.h",2),command);
        const bool finding=page==M::kPgFind;
        p.ui.Mark(Ui::Role::Toggle,finding);
        p.ui.Name(L"Search (Ctrl+K)");
        surface(command,cg.findH/2.f,finding,hit.hover);
        const auto findInk=finding?t.accentHi:t.text;
        if(cg.findLabel){
            constexpr float iconD=17.f,gap=5.f;
            const float label=c.Measure(L"Search",Weight::Medium,11.5f);
            const float start=findMid-(iconD+gap+label)/2.f;
            w::MotionIcon(c,glyph::Search,{start+iconD/2,y},iconD,findInk,false,p.ui.IconPhase(Ui::Id("cv.h",2),hit.clicked));
            c.Text(L"Search",Rect(start+iconD+gap,y-10,label+1.f,20),Weight::Medium,11.5f,findInk,Align::Center);
        }else w::MotionIcon(c,glyph::Search,{findMid,y},std::min(17.f,cg.findH-3.f),findInk,false,p.ui.IconPhase(Ui::Id("cv.h",2),hit.clicked));
        if(hit.clicked)dest=M::kPgFind;
        if(m.launchTab){
            auto linkHit=p.ui.Button(Ui::Id("cv.nav",M::kPgLinks),linkBox);
            const bool launching=page==M::kPgLinks;
            p.ui.Mark(Ui::Role::Toggle,launching);
            p.ui.Name(L"Go: website shortcuts");
            surface(linkBox,std::min(8.f,cg.launchH/3.f),launching,linkHit.hover);
            const auto ink=launching?t.accentHi:t.text;
            if(cg.launchLabel){
                w::MotionIcon(c,glyph::OpenNew,{linkMid,y-6.f},16.f,ink,false,p.ui.IconPhase(Ui::Id("cv.nav",M::kPgLinks),linkHit.clicked));
                c.Text(M::PageName(M::kPgLinks),Rect(linkBox.left+2.f,y+3.f,cg.launchW-4.f,13.f),Weight::Medium,9.5f,ink,Align::Center);
            }else w::MotionIcon(c,glyph::OpenNew,{linkMid,y},std::min(18.f,cg.launchH-3.f),ink,false,p.ui.IconPhase(Ui::Id("cv.nav",M::kPgLinks),linkHit.clicked));
            if(linkHit.clicked)dest=M::kPgLinks;
        }
        if (w::IconBtn(p.ui, t, Ui::Id("cv.h", 1), {r.right - gearW/2, y}, std::min(gearW - 2,Height(r)-4.f), glyph::Settings, compact?17.f:19.f)) {
            if (m.settingsOpen) m.CloseSettings();
            else { m.field = M::kFieldNone; m.fieldEdit.clear(); m.OpenSettings(); }
        }
        p.ui.Name(L"Settings");
        return dest;
    }
    if (!slim) {
        // Brand only: Scenes has one explicit destination in the header.
        for (int i = 0; i < 28; i++) {
            auto at = [&](int j) { return D2D1_POINT_2F{x + 10 + j, y + 3.4f * std::cos(j * .448799f)}; };
            c.Line(at(i), at(i + 1), t.accent, 2.8f);
        }
        x += 60;
    }
    auto icon = [&](int n, int g, const wchar_t *label) {
        float w0 = slim ? 34.f : 42.f;
        right -= w0;
        bool hit = w::IconBtn(p.ui, t, Ui::Id("cv.h", n), {right + w0 / 2, y}, std::min(w0 - 2,Height(r)-4.f), g, compact?17.f:20.f);
        p.ui.Name(label);
        return hit;
    };
    if (icon(1, glyph::Settings, L"Settings")) {
        if (m.settingsOpen)
            m.CloseSettings();
        else {
            m.field = M::kFieldNone;
            m.fieldEdit.clear();
            m.OpenSettings();
        }
    }
    if (icon(2, glyph::Search, L"Find or run a command"))
        dest = M::kPgFind;
    if (m.launchTab && m.SlotOf(M::kPgLinks)<0 && icon(6,glyph::OpenNew,L"Go: website shortcuts"))dest=M::kPgLinks;
    if (m.SlotOf(M::kPgLaunch) < 0 && icon(4, glyph::Tools, L"Quick tools"))
        dest = M::kPgLaunch;
    if (m.SlotOf(M::kPgScenes) < 0 && icon(5, glyph::Sparkle, L"Scenes and profiles"))
        dest = M::kPgScenes;
    int n = (int)m.pages.size(), active = m.SlotOf(page);
    if (active < 0)
        active = m.SlotOf(Parent(page));
    int shown = std::min(n, slim ? 6 : 8);
    if (!shown) return dest;
    static int start = 0, last = -2;
    if (last != page) {
        if (active >= 0)
            start = active / shown * shown;
        last = page;
    }
    if (n > shown) {
        if (icon(3, glyph::More, L"More pages"))
            start = start + shown < n ? start + shown : 0;
        start = std::clamp(start, 0, n - 1);
    } else
        start = 0;
    float step = (right - x - 6) / shown;
    for (int i = start; i < std::min(n, start + shown); ++i) {
        int id = m.pages[i];
        float mid = x + (i - start + .5f) * step;
        auto h = p.ui.Button(Ui::Id("cv.nav", id), Rect(mid-step/2,r.top+(compact?2.f:4.f),step,std::min(49.f,Height(r)-(compact?4.f:8.f))));
        p.ui.Mark(Ui::Role::Toggle, i == active);
        p.ui.Name(M::PageName(id));
        if (h.clicked)
            dest = id;
        float f = p.ui.Smooth(Ui::Id("cv.nh", id), h.hover ? 1.f : 0, 18);
        Color ink = i == active ? t.text : t.textDim.Mix(t.accentHi, f);
        bool iconOnly = step < 66 || c.Measure(M::PageName(id), Weight::Medium, compact?13.f:15.f) + 12 > step;
        if (iconOnly)
            NavIcon(c,id,{mid,y},compact?18.f:21.f,i==active?t.accentHi:ink,navTime,p.ui.IconPhase(Ui::Id("cv.nav",id),h.clicked));
        else
            c.Text(M::PageName(id), Rect(mid - step / 2, y - 14, step, 28), i == active ? Weight::Medium : Weight::Regular, compact?13.f:15.f,
                   ink, Align::Center);
        if (h.hover && iconOnly && Height(r)>=57.9f)
            c.Text(M::PageName(id), Rect(mid - 28, y + 11, 56, 14), Weight::Regular, 11, t.text, Align::Center);
    }
    if (active >= start && active < start + shown) {
        float a = x + (active - start + .5f) * step;
        float pos = m.reduceMotion || m.coveMotion == 2 ? a : p.ui.Smooth(Ui::Id("cv.select"), a, 23);
        float len = std::min(step * .64f, 46.f);
        c.Fill(Rect(pos - len / 2, r.bottom - 3, len, 3), 1.5f, t.accent);
    }
    if (p.ui.RClick(r))
        m.railAcross = true, m.railLen = Width(r), m.railThick = Height(r), m.studioAsk = M::kStudioPages;
    return dest;
}
int SideRail(PageCtx& p, int page) {
    if (!p.m.SideNavigation(Width(p.area)+36)) return -1;
    auto& c=p.ui.C(); auto& t=p.shell; auto r=p.area;
    const auto& ids=p.m.pages; std::array<D2D1_RECT_F,6> primaryBounds{};
    int active=Parent(page),dest=-1;
    SYSTEMTIME navTime{};GetLocalTime(&navTime);
    if(page==M::kPgTools) active=p.m.toolTab==M::kTabTodo?M::kPgToday:M::kPgHome;
    if(page==M::kPgLaunch) active=M::kPgControls;
    const float step=60.f, top=r.top+5; // fixed target positions across every drawer tab
    for(int i=0;i<6;++i){
        float x=i<3?r.left:r.right-SideRailInset+4;
        auto box=Rect(x,top+(i%3)*step,SideRailInset-4,step-5);
        primaryBounds[i]=box;
        auto h=p.ui.Button(Ui::Id("cv.nav",ids[i]),box);
        BeginPrimaryDrag(p,ids[i],box);
        bool on=active==ids[i];p.ui.Mark(Ui::Role::Toggle,on);p.ui.Name(M::PageName(ids[i]),p.m.primaryReorder?L"Drag or Ctrl+arrow to reorder":L"Press and hold to reorder");
        if(h.clicked&&!PrimaryDragging(p.m)&&!p.m.primaryReorder)dest=p.m.PrimaryTarget(ids[i]);if(h.clicked&&p.m.primaryReorder)p.ui.FocusOn(Ui::Id("cv.nav",ids[i]));if(on||h.hover)c.Fill(box,11,on?t.accent.Alpha(.14f):t.card);
        float mid=(box.left+box.right)/2;
        const float phase=p.m.primaryReorder?-1.f:p.ui.IconPhase(Ui::Id("cv.nav",ids[i]),h.clicked&&!PrimaryDragging(p.m));
        NavIcon(c,ids[i],{mid+PrimaryCue(p,i),(box.top+box.bottom)/2-7},20,on?t.accentHi:t.textDim,navTime,phase);
        PrimaryGrip(p,box);
        float labelSize=10.5f;
        const float room=Width(box)-8;
        if(c.Measure(M::PageName(ids[i]),Weight::Medium,labelSize)>room)labelSize=9.5f;
        c.Text(M::PageName(ids[i]),Rect(box.left+4,box.bottom-21,room,16),Weight::Medium,labelSize,on?t.accentHi:t.text,Align::Center);
        if(on){
            c.Fill(Rect(mid-9,box.bottom-3,18,2),1,t.accent);

        }
    }
    FinishPrimaryDrag(p,primaryBounds,dest);
    c.Line({r.left+SideRailInset,r.top+8},{r.left+SideRailInset,r.bottom-8},t.line,1,false);
    c.Line({r.right-SideRailInset,r.top+8},{r.right-SideRailInset,r.bottom-8},t.line,1,false);
    return dest;
}
static void Tool(M &m, int tab) {
    m.toolTab = tab;
    m.covePage = M::kPgTools;
}
static void Forecast(M &m) {
    m.OpenCal();
    m.calForecast = true;
}
static void Agenda(PageCtx &p, R r) {
    auto &m = p.m;
    auto &c = p.ui.C();
    auto &t = p.shell;
    const auto layout=LayoutNowTasks(Height(r),Width(r));
    if(layout.listHeight<=0)return;
    if(layout.events>0){
        const auto next=m.cals.NextUp(std::time(nullptr));
        SYSTEMTIME st{};GetLocalTime(&st);
        wchar_t date[80]={};
        GetDateFormatW(LOCALE_USER_DEFAULT,0,&st,L"ddd, MMM d",date,80);
        const float todayW=54.f;
        if(layout.events>=36.f){
            c.Text(date,Rect(r.left,r.top,Width(r)-todayW-6,20),Weight::Semi,12,t.text);
            const S summary=next.any?next.ev.title+L" · "+sys::cal::TimeText(next.ev.start):L"No upcoming events";
            c.Text(summary,Rect(r.left,r.top+20,Width(r),16),Weight::Regular,11.5f,next.any?t.text:t.textDim);
        }else{
            // During short transition frames prefer the real next event to
            // decorative headings; full date and summary return when settled.
            const S summary=next.any?next.ev.title:S(date);
            c.Text(summary,Rect(r.left,r.top,Width(r)-todayW-6,18),Weight::Medium,11.5f,t.text);
        }
        if(Chip(p,1,Rect(r.right-todayW,r.top,todayW,20),L"Today"))p.wantPage=M::kPgToday;
    }
    std::vector<int> pending;
    for(int i=0;i<(int)m.todos.size();++i)if(!m.todos[i].done)pending.push_back(i);
    const S heading=pending.empty()?L"Tasks":L"Tasks · "+std::to_wstring(pending.size());
    if(layout.inlineHeading||layout.count>0){
        const float headingW=layout.inlineHeading?Width(r)-layout.composerWidth-8:Width(r);
        c.Text(heading,Rect(r.left,r.top+layout.headingTop,headingW,layout.inlineHeading?kNowTaskComposer:layout.count),Weight::Medium,12,t.textDim);
    }
    const float fieldX=layout.inlineHeading?r.right-layout.composerWidth:r.left;
    QuickTodo(p,Rect(fieldX,r.top+layout.fieldTop,layout.composerWidth,kNowTaskComposer));
    R view{r.left,r.top+layout.listTop,r.right,r.bottom};
    constexpr float rowH=kNowTaskRow;
    static float taskScroll=0;
    static size_t previousPending=0;
    if(pending.size()>previousPending&&m.field==M::kFieldTodo)taskScroll=(float)pending.size()*rowH; // reveal the newest typed task
    previousPending=pending.size();
    if(pending.empty()){
        taskScroll=0;p.ui.Snap(Ui::Id("cv.agenda.scroll"),0);
        c.Text(L"No pending tasks",Rect(view.left,view.top,Width(view),rowH),Weight::Regular,12,t.textDim);
        return;
    }
    const float content=(float)pending.size()*rowH;
    const float off=sheet::Scroll(p.ui,"cv.agenda.scroll",taskScroll,view,content);
    c.PushClip(view);
    int toggle=-1;
    for(size_t n=0;n<pending.size();++n){
        int i=pending[n];float top=view.top+(float)n*rowH-off;
        R row=Rect(view.left,top,Width(view)-(content>Height(view)?12.f:0.f),rowH);
        if(row.bottom<=view.top||row.top>=view.bottom)continue;
        R hit{row.left,(std::max)(row.top,view.top),row.right,(std::min)(row.bottom,view.bottom)};
        auto h=p.ui.Button(Ui::Id("cv.agenda.todo",i),hit);
        p.ui.Mark(Ui::Role::Toggle,false);
        p.ui.Name(L"Complete task "+m.todos[i].text);
        if(h.hover)c.Fill(Inset(row,1,2),6,t.track);
        c.Icon(glyph::Box,{row.left+11,cy(row)},16,t.textDim);
        c.Text(m.todos[i].text,Rect(row.left+27,row.top+1,Width(row)-31,rowH-2),Weight::Regular,12,t.text);
        if(h.clicked)toggle=i;
    }
    c.PopClip();
    sheet::Fades(p.ui,t,"cv.agenda.scroll",view,off,content);
    if(toggle>=0){m.todos[toggle].done=true;m.SaveTodos();p.ui.Wake();}
}
static void OpenNotes(PageCtx& p,bool compose) {
    auto& m=p.m;
    m.nowNotes=true;m.nowRemoveNote=0;
    m.field=M::kFieldNone;m.fieldEdit.clear();
    if(compose){m.shelfField=M::kShelfNote;m.shelfNoteFor=0;m.shelfEdit.clear();}
    p.ui.Wake();
}
static void NowNotes(PageCtx& p) {
    auto& m=p.m;auto& ui=p.ui;auto& c=ui.C();const auto& t=p.shell;const auto r=p.area;
    const auto finish=[&]{if(m.shelfField==M::kShelfNote)m.CommitShelfNote();m.nowNotes=false;m.nowRemoveNote=0;ui.Wake();};
    const bool compactNotes=Width(r)<310.f;
    const float backW=compactNotes?48.f:62.f,newW=compactNotes?58.f:96.f;
    if(Chip(p,480,Rect(r.left,r.top,backW,27),L"Back")){finish();return;}
    c.Text(compactNotes?L"Notes":m.shelf.Keep()?L"Quick notes":L"Session notes",Rect(r.left+backW+8.f,r.top,(std::max)(0.f,Width(r)-backW-newW-16.f),28),Weight::Semi,compactNotes?15.f:19.f,t.text);
    if(Chip(p,481,Rect(r.right-newW,r.top,newW,27),compactNotes?L"New":L"New note")){
        if(m.shelfField==M::kShelfNote)m.CommitShelfNote();
        OpenNotes(p,true);
    }
    const bool typing=m.shelfField==M::kShelfNote;
    if(typing){
        auto entry=Rect(r.left,r.bottom-40,Width(r)-79,34);
        const auto id=Ui::Id("cv.notes.text");ui.Button(id,entry);ui.MarkText(id);ui.Name(L"Quick note");
        c.Fill(entry,8,t.cardHi);c.Stroke(entry,8,t.accent.Alpha(.65f),1);
        cove::text_entry::Draw(ui,t,id,Inset(entry,10.f,0.f),m.shelfEdit,m.EditFor(M::kTextShelfEdit),!m.textFocusSuspended,L"Write a quick note",Weight::Regular,12.5f);
        if(sheet::Act(ui,t,Ui::Id("cv.notes.save"),Rect(entry.right+7,entry.top,72,34),L"Save",true,false,!m.shelfEdit.empty())){m.CommitShelfNote();ui.Wake();}
    }
    std::vector<const sys::ShelfItem*> rows;
    const auto& items=m.shelf.Items();
    for(const auto& it:items)if(it.QuickNote())rows.push_back(&it);
    const size_t firstLegacy=rows.size();
    // Legacy AddText did not distinguish a typed quick note from manually saved text.
    // Keep those entries in their original Shelf collection, and expose them here read-only.
    for(const auto& it:items)if(it.EarlierSavedText())rows.push_back(&it);
    const auto view=R{r.left,r.top+37,r.right,r.bottom-(typing?48.f:2.f)};
    if(Height(view)<28.f||Width(view)<160.f)return;
    if(rows.empty()){c.Text(m.shelf.Keep()?L"No saved notes yet":L"Notes are kept for this session",Rect(view.left+8,view.top+8,Width(view)-16,27),Weight::Regular,13,t.textDim);return;}
    const float rowH=compactNotes?71.f:45.f;constexpr float legacyH=25.f;
    const bool legacy=firstLegacy<rows.size();
    const float content=static_cast<float>(rows.size())*rowH+(legacy?legacyH:0);
    static float scroll=0;static int visit=-1;
    if(visit!=m.pageVisit){visit=m.pageVisit;scroll=0;ui.Snap(Ui::Id("cv.notes.scroll"),0);}
    const float off=sheet::Scroll(ui,"cv.notes.scroll",scroll,view,content);
    const bool blocked=ui.Blocked();c.PushClip(view);float y=view.top-off;
    uint64_t erase=0;
    for(size_t i=0;i<rows.size();++i){
        if(legacy&&i==firstLegacy){c.Text(L"Earlier saved text (also in Shelf)",Rect(view.left+5,y,Width(view)-19,legacyH),Weight::Medium,11,t.textDim);y+=legacyH;}
        const auto& it=*rows[i];const auto row=Rect(view.left+2,y,Width(view)-17,rowH-4);y+=rowH;
        if(row.bottom<=view.top||row.top>=view.bottom)continue;
        ui.Block(blocked||row.top<view.top||row.bottom>view.bottom);
        c.Fill(row,8,t.card);
        // Measure actual text with Act's font/inset, so "Confirm" never ellipsizes.
        const float copyW=cove::layout::ActionWidth(c.Measure(L"Copy",Weight::Medium,12),55.f);
        const float removeW=cove::layout::ActionWidth((std::max)(
            c.Measure(L"Confirm",Weight::Medium,12),c.Measure(L"Remove",Weight::Medium,12)),64.f);
        const float buttons=it.QuickNote()?copyW+removeW+9.f:copyW+3.f;
        c.Text(it.text,Rect(row.left+10,row.top+3,Width(row)-(compactNotes?17.f:buttons+17.f),compactNotes?33.f:Height(row)-6.f),Weight::Regular,12.5f,t.text,Align::Left,&it.text);
        const auto key=static_cast<int>(it.id);
        const float actionY=compactNotes?row.bottom-30.f:row.top+7.f;
        if(sheet::Act(ui,t,Ui::Id("cv.notes.copy",key),Rect(row.right-buttons,actionY,copyW,27),L"Copy",false,false,true))m.shelf.Copy(it.id,sys::Shelf::kCopy,{});
        ui.Name(L"Copy note",it.text);
        if(it.QuickNote()){
            const bool confirm=m.nowRemoveNote==it.id;
            if(sheet::Act(ui,t,Ui::Id("cv.notes.remove",key),Rect(row.right-3.f-removeW,actionY,removeW,27),confirm?L"Confirm":L"Remove",false,false,true)){
                if(confirm)erase=it.id;else m.nowRemoveNote=it.id;
                ui.Wake();
            }
            ui.Name(confirm?L"Confirm removal of this note":L"Remove note");
        }
    }
    ui.Block(blocked);c.PopClip();sheet::Fades(ui,t,"cv.notes.scroll",view,off,content);
    if(erase){m.shelf.Remove(erase);m.nowRemoveNote=0;ui.Wake();}
}
static void Now(PageCtx &p) {
    auto &m = p.m;
    R r = p.area;
    if(m.nowNotes){NowNotes(p);return;}
    const bool editing=m.nowShortcutEdit;
    bool stackShortcuts=narrow(r)&&(editing||Height(r)>300.f);
    bool tall=narrow(r)&&(editing||Height(r)>410.f);
    float split = std::floor(Width(r) * .54f);
    float footer = editing ? (stackShortcuts ? 282.f : 156.f) : (stackShortcuts ? 166.f : 100.f);
    float y = editing?r.top:r.bottom - footer;
    auto &c = p.ui.C();
    bool agendaAvailable=false;
    if(!editing){
    float h = tall ? std::min(170.f,y-r.top-kNowTasksMinimum-14.f) : std::min({208.f, y - r.top - 9, (split - 14) * .54f});
    R media = Rect(r.left, r.top, tall ? Width(r) : split - 14, h);
    if (m.hasTrack)
        CovePlayer(p, media);
    else
        Landscape(p, media);
    if (p.ui.RClick(media)) TogglePin(m,m.hasTrack?0:4);
    R a = tall ? R{r.left + 8, media.bottom + 8, r.right - 8, y - 6} : R{r.left + split + 15, r.top + 6, r.right - 10, y - 5};
    if (!tall)
        c.Line({r.left + split, r.top + 10}, {r.left + split, y - 14}, p.shell.line, 1);
    agendaAvailable=Height(a)>=kNowTasksMinimum;
    if (agendaAvailable) Agenda(p,a);
    Rule(p, {r.left, y, r.right, y});
    }
    // The footer is a stable region; active states replace a shortcut rather
    // than growing a new row. Edit mode never starts or stops a tool.
    const float widgetsW=!editing&&m.contextualIsland?(Width(r)<346.f?66.f:94.f):0.f;
    const float notesW=!editing&&Width(r)>=180.f?(Width(r)<346.f?58.f:76.f):0.f;
    const float widgetsX=r.right-38.f-widgetsW,notesX=widgetsX-(widgetsW>0.f?6.f:0.f)-notesW;
    const float titleW=editing?(std::max)(0.f,Width(r)-137.f):(std::max)(0.f,notesX-r.left-11.f);
    if(editing||titleW>=48.f){
    c.Text(editing?L"Quick actions · choose up to four":(titleW>=85.f?L"Quick actions":L"Actions"), Rect(r.left + 5, y + 1, titleW, 27), Weight::Medium, 13, p.shell.textDim);
    }
    if (w::IconBtn(p.ui, p.shell, Ui::Id("cv.chip",410), {r.right-18,y+14},28,editing?glyph::Check:glyph::Edit,16)) {
        if (editing && (m.field==M::kFieldQuickTimer || m.field==M::kFieldQuickFocus)) {
            m.CommitField();
        }
        if(!editing||(m.field!=M::kFieldQuickTimer&&m.field!=M::kFieldQuickFocus)){m.nowShortcutEdit=!editing;p.ui.Wake();}
    }
    p.ui.Name(editing ? L"Finish editing shortcuts" : L"Customize quick actions");
    if(notesW>0.f&&Chip(p,413,Rect(notesX,y+2,notesW,25),L"Notes")){OpenNotes(p,false);return;}
    if(widgetsW>0.f&&Chip(p,412,Rect(widgetsX,y+2,widgetsW,25),L"Widgets")){m.coveMessage=L"float";p.wantPage=M::kPgFind;}
    static const wchar_t* const names[] = {L"Timer", L"Stopwatch", L"Focus", L"Capture", L"Snip", L"Clipboard", L"New task", L"Quick note"};
    static const int icons[] = {glyph::Timer, glyph::Watch, glyph::Eco, glyph::Camera, glyph::Snip, glyph::Shelf, glyph::Add, glyph::Edit};
    std::vector<int> visible;
    for (int i = 0; i < 8; ++i) if ((i!=3 || m.CaptureEnabled()) && (editing || ((m.nowShortcutMask & (1 << i)) && visible.size()<4))) visible.push_back(i);
    if (visible.empty()) {
        c.Text(L"No shortcuts selected. Use the pencil to add them.", Rect(r.left + 7, y + 28, Width(r) - 14, 37), Weight::Regular, 12, p.shell.textDim);
        return;
    }
    const int cols = std::min(stackShortcuts ? 2 : 4, (int)visible.size());
    const int rows=(static_cast<int>(visible.size())+cols-1)/cols;
    const float slot=Width(r)/cols,rowH=editing?std::clamp((Height(r)-35.f)/rows,54.f,62.f):66.f;
    for (int n = 0; n < (int)visible.size(); ++n) {
        int i = visible[n];
        const float headGap=editing?29.f:34.f;
        auto box = Rect(r.left+n%cols*slot+3,y+headGap+n/cols*rowH,slot-6,rowH-5-(headGap-29.f));
        c.Fill(box, 9, p.shell.card);
        if (editing) {
            bool checked = (m.nowShortcutMask & (1 << i)) != 0;
            float head = (i == 0 || i == 2) ? 24.f : Height(box);
            const bool picked=Row(p,450+i,Rect(box.left,box.top,Width(box),head),checked?glyph::BoxOn:glyph::Box,names[i],L"",checked);
            p.ui.Mark(Ui::Role::Toggle,checked);
            if(picked){
                int chosen=0;for(int bit=0;bit<8;++bit)if((bit!=3 || m.CaptureEnabled()) && (m.nowShortcutMask&(1<<bit)))++chosen;
                if(checked || chosen<4){m.SetPref(m.nowShortcutMask,L"CoveQuickComposeMask",m.nowShortcutMask^(1<<i));p.ui.Wake();}
            }
            if (i == 0 || i == 2) {
                int& mins = i == 0 ? m.nowTimerMins : m.nowFocusMins;
                const wchar_t* pref = i == 0 ? L"CoveQuickTimerMins" : L"CoveQuickFocusMins";
                int max = i == 0 ? 1440 : 180;
                float bY = box.bottom - 27;
                int kind=i==0?M::kFieldQuickTimer:M::kFieldQuickFocus;
                const auto step = [&](int id, R rect, bool increase) {
                    // An in-progress valid value is the step's origin, not its
                    // previous saved preference. Invalid input remains editable.
                    const int seconds = m.field == kind ? duration::Parse(m.fieldEdit) : mins * 60;
                    const bool valid = seconds > 0 && seconds % 60 == 0 && seconds / 60 <= max;
                    const int origin = seconds / 60;
                    const int next = duration::StepMinutes(origin, max, increase);
                    const bool enabled = valid && next != origin;
                    const wchar_t* label = increase ? L"+" : L"-";
                    if (!enabled) {
                        // Preserve the existing chip silhouette, but register no
                        // hit or keyboard target and show a subdued disabled ink.
                        const float radius = w::ControlRadius(Height(rect));
                        c.Fill(rect, radius, p.shell.cardHi);
                        c.Stroke(rect, radius, p.shell.hairTop, 1);
                        c.Text(label, Inset(rect,w::ControlInset(Width(rect)),0),
                               Weight::Medium, 11.5f, p.shell.textLow, Align::Center);
                        return;
                    }
                    const bool clicked = Chip(p, id, rect, label);
                    p.ui.Name(increase ? L"Increase minutes" : L"Decrease minutes");
                    if (clicked) {
                        if (m.field == kind) m.CommitField();
                        if (m.field != kind) m.SetPref(mins, pref, next);
                    }
                };
                step(460 + i, Rect(box.left + 5, bY, 26, 21), false);
                MinutesField(p,Rect(box.left+32,bY,Width(box)-64,21),kind,mins,max);
                step(470 + i, Rect(box.right - 31, bY, 26, 21), true);
            }
            continue;
        }
        if(i==4){
            const float gap=3.f, half=(Height(box)-gap-4.f)/2.f;
            const auto area=Rect(box.left+3,box.top+2,Width(box)-6,half);
            const auto screen=Rect(box.left+3,area.bottom+gap,Width(box)-6,half);
            if(sheet::Act(p.ui,p.shell,Ui::Id("cv.snip.area"),area,L"Area snip",false,false,true))m.capAsk=M::kCapShot;
            p.ui.Name(L"Capture a selected area");
            if(sheet::Act(p.ui,p.shell,Ui::Id("cv.snip.screen"),screen,L"Full screen",false,false,true))m.capAsk=M::kCapScreen;
            p.ui.Name(L"Capture an entire screen");
            continue;
        }
        if (i >= 4) {
            if(Row(p,400+i,box,icons[i],names[i])){
                if(i==5)p.wantPage=M::kPgShelf;
                else if(i==6){
                    if(agendaAvailable){if(m.field!=M::kFieldTodo){m.field=M::kFieldTodo;m.fieldEdit.clear();}p.ui.Wake();}
                    else {p.wantPage=M::kPgToday;p.wantCompose=PageCtx::NewTask;} // tiny transition frame only
                }
                else {OpenNotes(p,true);return;}
            }
            continue;
        }
        if (i == 3) {
            if (Row(p, 403, box, glyph::Camera, m.recorder ? L"Recording" : L"Capture", L"", !!m.recorder)) p.wantPage = M::kPgCapture;
            continue;
        }
        bool active = i == 0 ? m.timerOn : i == 1 ? m.swOn || m.swAccum : m.focusOn;
        int pin=i==0?1:i==1?5:2;
        if(m.contextualIsland){
            if(w::IconBtn(p.ui,p.shell,Ui::Id("cv.quick.pin",i),{box.right-14,box.top+13},24,glyph::Window,14,true,HasPin(pin)))TogglePin(m,pin);
            p.ui.Name(HasPin(pin)?S(L"Unpin ")+names[i]:S(L"Pin ")+names[i]);
        }
        if (!active) {
            S label = names[i];
            if (i == 0 || i == 2) label += L" " + std::to_wstring(i == 0 ? m.nowTimerMins : m.nowFocusMins) + L"m";
            if (Row(p,400+i,Rect(box.left,box.top,Width(box)-(m.contextualIsland?30.f:0.f),Height(box)),icons[i],label)) {
                if (i == 0) m.StartTimer(m.nowTimerMins * 60);
                else if (i == 1) m.SwToggle();
                else m.StartFocus(m.nowFocusMins, m.nowBreakMins);
                p.ui.Wake();
            }
            continue;
        }
        bool paused = i == 0 ? m.timerPaused : i == 1 ? !m.swOn : m.focusPaused;
        const wchar_t* name = i == 2 && m.focusBreak ? L"Break" : names[i];
        S time = fmt::Clock(i == 0 ? std::ceil(m.TimerLeft()) : i == 1 ? m.SwMs() / 1000. : std::ceil(m.FocusLeft()));
        c.Fill(box, 9, p.shell.accent.Alpha(.10f));
        float right = box.right - 63;
        float controlY=box.bottom-17;
        if (w::IconBtn(p.ui, p.shell, Ui::Id("cv.pause", i), {right + 15, controlY}, 28, paused ? glyph::Play : glyph::Pause, 17)) {
            if (i == 0) m.TimerPause(!paused);
            else if (i == 1) m.SwToggle();
            else m.FocusPause(!paused);
            p.ui.Wake();
        }
        p.ui.Name((paused ? S(L"Resume ") : S(L"Pause ")) + name);
        if (w::IconBtn(p.ui, p.shell, Ui::Id("cv.end", i), {box.right - 15, controlY}, 28, i == 1 ? glyph::Restart : glyph::Stop, 15)) {
            if (i == 0) m.StopTimer();
            else if (i == 1) m.SwReset();
            else m.StopFocus();
            p.ui.Wake();
        }
        p.ui.Name(i == 1 ? L"Reset stopwatch" : i == 2 ? L"End focus" : L"End timer");
        R label{box.left, box.top, right, box.bottom};
        if (p.ui.Button(Ui::Id("cv.detail", i), label).clicked) Tool(m, i);
        p.ui.Name(name, time);
        c.Text(name, Rect(label.left + 9, label.top + 4, Width(label) - 12, 17), Weight::Regular, 10.5f, p.shell.textDim);
        c.Text(time, Rect(label.left + 9, label.top + 27, Width(label) - 12, 24), Weight::Semi, 14, p.shell.text);
    }
}
static SYSTEMTIME Date(int key) {
    SYSTEMTIME s{};
    s.wYear = (WORD)(key / 10000);
    s.wMonth = (WORD)(key / 100 % 100);
    s.wDay = (WORD)(key % 100);
    FILETIME ft{};
    if (SystemTimeToFileTime(&s, &ft))
        FileTimeToSystemTime(&ft, &s);
    return s;
}
static S FormatDate(int key, const wchar_t *format) {
    auto st = Date(key);
    wchar_t out[100] = {};
    GetDateFormatW(LOCALE_USER_DEFAULT, 0, &st, format, out, 100);
    return out;
}
static void Today(PageCtx &p) {
    auto &m = p.m;
    auto &c = p.ui.C();
    auto &t = p.shell;
    R r = p.area;
    int now = M::TodoToday();
    static int selected = 0, range = 0;
    if (!selected)
        selected = now;
    bool tall = narrow(r) && Height(r)>380.f;
    // Both calendar and agenda are inside the same stable content rectangle.
    const float gap = 12;
    float calH = std::min(280.f, std::max(170.f, Height(r) * .46f));
    R left = tall ? Rect(r.left, r.top, Width(r), calH) : Rect(r.left, r.top, Width(r) * .49f - gap, Height(r));
    R right = tall ? R{r.left, left.bottom + gap, r.right, r.bottom} : R{left.right + gap, r.top, r.right, r.bottom};
    auto fill = [&](R box) { c.Fill(box, 12, t.card); c.Stroke(box, 12, t.hairTop.Alpha(.55f), 1); };
    fill(left); fill(right);
    R a = Inset(left, 12, 10), b = Inset(right, 12, 10);
    float y = a.top;
    int first = selected / 100 * 100 + 1;
    if (Chip(p, 50, Rect(a.right - 138, y, 34, 30), L"‹"))
        selected = range ? M::TodoAddDays(selected, -7) : M::TodoAddDays(first, -1);
    if (Chip(p, 51, Rect(a.right - 34, y, 34, 30), L"›"))
        selected = range ? M::TodoAddDays(selected, 7) : M::TodoAddDays(first, 32) / 100 * 100 + 1;
    if (Chip(p, 52, Rect(a.right - 99, y, 60, 30), L"Today"))
        selected = now;
    first = selected / 100 * 100 + 1;
    auto monthLabel = FormatDate(selected, L"MMMM yyyy");
    if (c.Measure(monthLabel, Weight::Medium, 20) > Width(a) - 150) monthLabel = FormatDate(selected, L"MMM yyyy");
    c.Text(monthLabel, Rect(a.left + 6, y, Width(a) - 150, 30), Weight::Medium, 20, t.text);
    y += 37;
    int base = range ? selected : first;
    int start = M::TodoAddDays(base, -((Date(base).wDayOfWeek + 6) % 7));
    float cell = Width(a) / 7, step = std::max(12.f, (Height(a) - 101) / 6);
    if (range) step = std::min(44.f, step * 2);
    int count = range ? 7 : 42;
    int clicked = 0;
    bool calm = m.reduceMotion || m.coveMotion == 2;
    int slotIndex = 0;
    for (int index = 0; index < count; index++)
        if (M::TodoAddDays(start, index) == selected) {
            slotIndex = index;
            break;
        }
    float activeX = a.left + cell * (slotIndex % 7 + .5f), activeY = y + 23 + step * (slotIndex / 7 + .5f);
    float dotX = calm ? activeX : p.ui.Smooth(Ui::Id("cv.date.x"), activeX, 24);
    float dotY = calm ? activeY : p.ui.Smooth(Ui::Id("cv.date.y"), activeY, 24);
    const auto marks=CalendarDay(step,cell);
    float dotR = std::min(16.f, std::min(step,cell) * .44f);
    if (!calm && std::hypot(dotX - activeX, dotY - activeY) < 110)
        c.Dot({dotX, dotY}, dotR, t.accent);
    else
        c.Dot({activeX, activeY}, dotR, t.accent);

    for (int i = 0; i < count; i++) {
        int d = M::TodoAddDays(start, i);
        float x = a.left + cell * (i % 7 + .5f), iy = y + 23 + step * (i / 7 + .5f);
        if (i < 7)
            c.Text(FormatDate(d, L"ddd"), Rect(x - cell / 2, y, cell, 20), Weight::Regular, 11, t.textDim, Align::Center);
        R slot = Rect(x - cell / 2, iy - step / 2, cell, step);
        auto hit = p.ui.Button(Ui::Id("cv.day", i), slot);
        p.ui.Name(FormatDate(d, L"dddd MMMM d"));
        if (hit.clicked) {
            clicked = d;
            p.ui.Wake();
        }
        bool pick = d == selected;
        float radius = dotR;
        if (!pick && (hit.hover || d == now))
            c.Dot({x, iy}, radius, t.accent.Alpha(d == now ? .18f : .09f));
        c.Text(std::to_wstring(d % 100), Rect(slot.left,slot.top+marks.textShift,Width(slot),Height(slot)), Weight::Medium, marks.textSize,
               pick && (std::hypot(activeX - dotX, activeY - dotY) < 10 || std::hypot(activeX - dotX, activeY - dotY) >= 110)
                   ? t.onAccent
               : range || d / 100 == selected / 100 ? t.text
                                                    : t.textLow,
               Align::Center);
        if (m.TodoDueOn(d / 10000, d / 100 % 100, d % 100) || m.cals.HasEvents(d / 10000, d / 100 % 100, d % 100))
            c.Dot({x, iy + (std::min)(marks.markerOffset,(std::max)(0.f,radius-marks.markerRadius))}, marks.markerRadius, pick ? t.onAccent : t.accentHi);
    }
    if (clicked)
        selected = clicked;
    if (range) {
        c.Text(L"Select a day to see its agenda", Rect(a.left + 3, y + 26 + step, Width(a) - 6, 28),
               Weight::Regular, 12, t.textDim, Align::Center);
    }
    float switchW = std::min(82.f, Width(a) * .215f);
    float detailW = (Width(a) - switchW - 14) / 2;
    if (Chip(p, 53, Rect(a.left, a.bottom - 34, switchW, 30), range ? L"Month" : L"Week"))
        range = !range;
    if (Chip(p, 54, Rect(a.left + switchW + 7, a.bottom - 34, detailW, 30), detailW < 111 ? L"Details" : L"Calendar details"))
        m.OpenCal();
    // Show the reading and its source together in the forecast detail.
    if (Chip(p,55,Rect(a.right-detailW,a.bottom-34,detailW,30),m.wx.valid?L"Forecast":L"Weather")) {
        if (m.wx.valid)
            Forecast(m);
        else {
            m.OpenSettings();
            m.setQuery = L"Weather";
            m.setPick = true;
        }
    }
    c.Text(FormatDate(selected, L"dddd d"), Rect(b.left, b.top, Width(b) - 85, 32), Weight::Medium, 19, t.text);
    if (Chip(p, 56, Rect(b.right - 78, b.top, 78, 30), L"+ Event"))
        sys::OpenUri(sys::cal::Calendars::NewEventUrl(selected / 10000, selected / 100 % 100, selected % 100).c_str());
    float line = b.top + 37;
    // Reserve a stable agenda band, so the tasks section never jumps when
    // calendar data arrives or a selected day has a different event count.
    const float taskTop = std::min(b.bottom - 95, b.top + std::clamp(Height(b)*.50f,135.f,205.f));
    auto events = m.cals.Day(selected / 10000, selected / 100 % 100, selected % 100);
    if (events.empty()) {
        c.Text(L"No events scheduled", Rect(b.left, line, Width(b), 26), Weight::Regular, 13, t.textDim);
        line += 29;
    }
    if (!events.empty() && taskTop-line>=28.f) {
        constexpr float eventRow=30.f;
        R eventView{b.left,line,b.right,taskTop-5};
        static float eventScroll=0;
        static int eventDay=0;
        if(eventDay!=selected){eventDay=selected;eventScroll=0;}
        const float content=float(events.size())*eventRow;
        const float off=sheet::Scroll(p.ui,"cv.today.events",eventScroll,eventView,content);
        const float scrollbar=content>Height(eventView)?12.f:0.f;
        const bool reach=Inside(eventView,p.ui.In().mouse)||p.ui.Keyed();
        c.PushClip(eventView);
        line=eventView.top-off;
        for(size_t i=0;i<events.size();++i,line+=eventRow){
            if(line+eventRow<=eventView.top||line>=eventView.bottom)continue;
            const auto& e=events[i];
            const bool join=!e.link.empty()&&std::time(nullptr)>=e.start-sys::cal::kJoinLead&&std::time(nullptr)<sys::cal::EndOf(e);
            const float eventRight=b.right-scrollbar;
            if(join&&reach&&w::Chip(p.ui,p.shell,Ui::Id("cv.today.join",(int)i),Rect(eventRight-58,line,58,26),L"Join",true))
                sys::OpenUri(e.link.c_str());
            c.Text(e.allDay?S(L"All day"):sys::cal::TimeText(e.start),Rect(b.left,line,82,27),Weight::Medium,12,t.accentHi);
            c.Text(e.title,Rect(b.left+84,line,std::max(0.f,eventRight-b.left-84-(join?62.f:0.f)),27),Weight::Regular,13,t.text);
        }
        c.PopClip();
        sheet::Fades(p.ui,t,"cv.today.events",eventView,off,content);
    }
    if (taskTop >= b.top + 64) {
        Rule(p, {b.left, taskTop, b.right, taskTop});
        c.Text(L"All tasks", Rect(b.left, taskTop + 7, Width(b), 23), Weight::Medium, 13, t.textDim);
        if (taskTop + 75 < b.bottom) TodoList(p, {b.left, taskTop + 33, b.right, b.bottom});
    }
}
struct Action {
    int icon;
    const wchar_t *name;
    const wchar_t *detail;
    int cmd;
};
enum Cmd {
    Wifi = 50,
    Bluetooth,
    Mixer,
    Quiet,
    Mic,
    Audio,
    Calendar,
    Weather,
    Settings,
    Awake,
    Nav,
    Layout,
    Restore,
    Theme,
    ToggleSw,
    Pause,
    EndScene,
    Scene0,
    Scene1,
    Scene2,
    Scene3,
    PinMedia,
    PinTimer,
    PinFocus,
    PinPerf,
    PinClock,
    PinWatch,
    KeyboardLanguage,
    ColorPicker,
    Tab = 100
};
const Action devices[] = {{glyph::Wifi, L"Wi-Fi", L"Nearby networks", Wifi},
                          {glyph::Bluetooth, L"Bluetooth", L"Pair and share", Bluetooth},
                          {glyph::Tune, L"Audio mixer", L"Apps and outputs", Mixer},
                          {glyph::System, L"Performance", L"CPU, memory, GPU", M::kPgSystem},
                          {glyph::Network, L"Network", L"Traffic and latency", M::kPgNetwork},
                          {glyph::Mic, L"Microphone", L"Toggle mute", Mic},
                          {glyph::Dnd, L"Do not disturb", L"Cove alerts", Quiet},
                          {glyph::Coffee, L"Keep awake", L"Prevent sleep", Awake}};
const Action apps[] = {{glyph::Timer, L"Timer", L"Custom duration", Tab},
                       {glyph::Eco, L"Focus", L"Work and rest", Tab + 2},
                       {glyph::Bell, L"Alarms", L"Schedule a reminder", Tab + 3},
                       {glyph::Camera, L"Capture", L"Screenshots and video", M::kPgCapture},
                       {glyph::Watch, L"Stopwatch", L"Record laps", Tab + 1},
                       {glyph::BoxOn, L"Tasks", L"To-do list", Tab + 4},
                       {glyph::Pad, L"Games", L"Sessions and clips", M::kPgGames},
                       {glyph::Dashboard, L"Widgets", L"Personal workspace", M::kPgWidgets},
                       {glyph::Server, L"Servers", L"Availability checks", Tab + 5},
                       {glyph::Music, L"Media", L"Player and lyrics", M::kPgMedia}};
const Action extras[] = {{glyph::OpenNew,L"Go",L"Open links and website shortcuts",M::kPgLinks},
                         {glyph::Dashboard, L"Dashboard", L"Live system status and session controls", M::kPgClassic},
                         {glyph::Schedule, L"Now", L"Home", M::kPgHome},
                         {glyph::Calendar, L"Today", L"Calendar and tasks", M::kPgToday},
                         {glyph::Shelf, L"Shelf", L"Clipboard history, files, notes", M::kPgShelf},
                         {glyph::Tune, L"Controls", L"Devices", M::kPgControls},
                         {glyph::Power, L"System actions", L"Power and extra controls", M::kPgLaunch},
                         {glyph::Sparkle, L"Scenes", L"Profiles and automations", M::kPgScenes},
                         {glyph::Calendar, L"Calendar details", L"Accounts and events", Calendar},
                         {glyph::Settings, L"Cove Settings", L"Look and behavior", Settings},
                         {glyph::Layout, L"Edit tabs", L"Custom layout navigation", Nav},
                         {glyph::VolumeOff, L"Sound", L"Toggle speaker mute", Audio},
                         {glyph::Workspaces, L"Remember windows", L"Save current window positions", Layout},
                         {glyph::Window, L"Restore windows", L"Move saved windows back", Restore},
                         {glyph::Watch, L"Start or pause stopwatch", L"Toggle", ToggleSw},
                         {glyph::Pause, L"Pause or resume timer", L"Toggle", Pause},
                         {glyph::Timer, L"Deep work", L"Start scene", Scene0},
                         {glyph::Meeting, L"Meeting", L"Start scene", Scene1},
                         {glyph::Movie, L"Cinema", L"Start scene", Scene2},
                         {glyph::Tune, L"Studio", L"Start scene", Scene3},
                         {glyph::Music, L"Float music", L"Pin or unpin a player", PinMedia},
                         {glyph::Timer, L"Float timer", L"Pin or unpin a countdown", PinTimer},
                         {glyph::Eco, L"Float focus", L"Pin or unpin a focus session", PinFocus},
                         {glyph::System, L"Float performance", L"Pin or unpin CPU and memory", PinPerf},
                         {glyph::Schedule, L"Float clock", L"Pin or unpin time", PinClock},
                         {glyph::Watch,L"Float stopwatch",L"Pin or unpin elapsed time",PinWatch},
                         {glyph::Stop, L"End scene", L"Restore previous values", EndScene},
                         {glyph::ClearDay, L"Forecast", L"Weather", Weather},
                         {glyph::Keys, L"Keyboard language", L"Open Windows input language settings", KeyboardLanguage},
                         {glyph::Edit,L"Color picker",L"Pick a color from the screen",ColorPicker}};
static void Run(M &m, int cmd) {
    if(cmd>=FirstPalette){
        ApplyPalette(m,cmd-FirstPalette);m.fieldEdit=L"themes";m.coveResult=cmd-FirstPalette;m.coveMessage.clear();return;
    }
    m.field = M::kFieldNone;
    m.fieldEdit.clear();
    if (cmd < M::kPageIds) {
        m.covePage = m.PrimaryTarget(cmd);
        return;
    }
    if (cmd >= Tab) {
        Tool(m, cmd - Tab);
        return;
    }
    if (cmd >= PinMedia && cmd <= PinWatch) {
        int index = cmd - PinMedia;
        TogglePin(m, index);
        if (!m.coveMessage.starts_with(L"Could not"))
            m.coveMessage = HasPin(index) ? L"Floating window open. Drag to move it." : L"Floating window closed";
        return;
    }
    if (cmd >= Scene0 && cmd <= Scene3) {
        StartScene(m, cmd - Scene0);
        m.covePage = M::kPgScenes;
        return;
    }
    switch (cmd) {
    case Wifi:
        m.OpenWifi();
        break;
    case Bluetooth:
        m.OpenBt();
        break;
    case Mixer:
        m.OpenMixer();
        break;
    case Mic:
        m.ToggleMic();
        break;
    case Audio:
        m.ToggleMute();
        break;
    case Quiet:
        m.SetQuiet(!m.quiet);
        break;
    case ColorPicker:
        m.pickPending=true;
        break;
    case Awake:
        m.SetAwake(!m.awake);
        break;
    case Calendar:
        m.OpenCal();
        break;
    case Weather:
        if (m.wx.valid)
            Forecast(m);
        else {
            m.OpenSettings();
            m.setQuery = L"Weather";
            m.setPick = true;
        }
        break;
    case KeyboardLanguage:
        sys::OpenUri(L"ms-settings:regionlanguage");
        m.coveMessage=L"Windows language settings requested";
        break;
    case Settings:
        m.OpenSettings();
        break;
    case Nav:
        m.studioAsk = M::kStudioPages;
        break;
    case Layout:
    case Restore:
        SnapLayout(m, cmd == Restore);
        return;
    case Pause:
        if (m.timerOn)
            m.TimerPause(!m.timerPaused);
        Tool(m, M::kTabTimer);
        break;
    case ToggleSw:
        m.SwToggle();
        Tool(m, M::kTabWatch);
        break;
    case EndScene:
        Leave(m);
        m.covePage = M::kPgScenes;
        break;
    }
}
static void Grid(PageCtx &p, bool controls) {
    auto &m = p.m;
    auto &c = p.ui.C();
    R r = p.area;
    bool tall = narrow(r);
    float footer = controls ? 40.f : 47.f;
    if (controls) {
        // One integrated control surface, above the device grid. Both slots
        // reserve identical space before asynchronous brightness data arrives.
        const float gap = 10;
        const float bandH = 68;
        R band = Rect(r.left, r.top, Width(r), bandH);
        c.Fill(band, 10, p.shell.card);
        const float half = Width(band) / 2;
        c.Line({band.left + half, band.top + 13}, {band.left + half, band.bottom - 13}, p.shell.line, 1, false);
        auto lane = [&](bool second) {
            float x = band.left + (second ? half : 0);
            return Rect(x + 10, band.top + 26, half - 20, 32);
        };
        c.Text(L"OUTPUT VOLUME", Rect(band.left + 14, band.top + 7, half - 28, 23), Weight::Medium, 11.5f, p.shell.textDim);
        c.Text(L"DISPLAY BRIGHTNESS", Rect(band.left + half + 14, band.top + 7, half - 28, 23), Weight::Medium, 11.5f, p.shell.textDim);
        float v = std::clamp(m.vol, 0.f, 1.f);
        bool mute = false;
        if (w::Pill(p.ui, p.shell, Ui::Id("cv.sound"), lane(false), m.muted ? glyph::VolumeOff : glyph::VolumeUp, v, &mute, m.muted)) m.SetVol(v);
        if (mute) m.ToggleMute();
        if (m.brightPct >= 0) {
            float light = std::clamp(m.brightPct / 100.f, 0.f, 1.f);
            if (w::Pill(p.ui, p.shell, Ui::Id("cv.light"), lane(true), glyph::Bright, light, nullptr)) m.SetBright(light);
        } else {
            R box = lane(true);
            c.Icon(glyph::Bright, {box.left + 18, cy(box)}, 20, p.shell.textLow);
            c.Text(L"Unavailable", Rect(box.left + 37, box.top, Width(box) - 41, Height(box)), Weight::Regular, 12, p.shell.textDim);
        }
        r.top = band.bottom + gap;
    }
    std::vector<int> indices;
    for(int i=0;i<(controls?(int)std::size(devices):(int)std::size(apps));++i)
        if(controls || (apps[i].cmd!=M::kPgCapture || m.CaptureEnabled()) && (apps[i].cmd!=M::kPgGames || m.GameEnabled())) indices.push_back(i);
    int n=(int)indices.size();
    int cols = tall ? 2 : controls && Width(r) >= 640 ? 4 : 3;
    int rows = (n + cols - 1) / cols;
    float step = Width(r) / cols, h = (Height(r) - footer) / rows;
    for (int i = 0; i < n; i++) {
        auto &a = controls ? devices[indices[i]] : apps[indices[i]];
        R box = Rect(r.left + i % cols * step, r.top + i / cols * h, step - 6, h - 5);
        bool active = (a.cmd == Quiet && m.quiet) || (a.cmd == Mic && m.micMuted) || (a.cmd == Awake && m.awake);
        c.Fill(box, 9, active ? p.shell.accent.Alpha(.14f) : p.shell.card);
        if(controls && a.cmd==M::kPgSystem && Width(box)>=92.f && Height(box)>=40.f){
            using namespace cove::trends;
            const auto hit=p.ui.Button(Ui::Id("cv.performance"),box);
            p.ui.Name(L"Performance details",L"CPU, memory and GPU");
            if(hit.hover)c.Fill(box,9,p.shell.track);
            if(hit.clicked)p.wantPage=M::kPgSystem;
            if(p.ui.RClick(box))p.wantPage=M::kPgSystem;
            const int third=Third(m.performanceThird);
            if(third==Gpu)p.performanceGpuVisible=true;
            const float room=Width(box)-12.f, lane=room/3.f, top=box.top+4;
            const auto& d=third==Disk?m.DashboardDrive():M::DriveReading{};
            const float value[]={m.cpuHist.Last(),m.ramHist.Last(),static_cast<float>(m.stats.gpu),d.valid?1.f-static_cast<float>(static_cast<double>(d.available)/d.total):-1.f,m.downHist.Last()};
            const bool valid[]={m.cpuHist.Version()!=0,m.ramHist.Version()!=0,m.PerformanceGpuValid(),d.valid,m.downHist.Version()!=0};
            const wchar_t* const labels[]={L"CPU",L"RAM",L"GPU",L"Disk",L"Net"};
            const int ids[]={Cpu,Ram,third};
            if(Height(box)>=62.f)c.Text(L"Performance",Rect(box.left+6,top,room,18),Weight::Medium,11.5f,p.shell.text);
            const float y=Height(box)>=62.f?top+19:top;
            for(int j=0;j<3;++j){
                int k=ids[j];float x=box.left+6+j*lane;
                c.Text(labels[k],Rect(x,y,lane-3,15),Weight::Medium,10,p.shell.textDim,Align::Center);
                const std::wstring shown=valid[k]?(k==Network?fmt::Rate(value[k]):w::Pct(value[k])):L"--";
                c.Text(shown,Rect(x,y+14,lane-3,17),Weight::Semi,11,p.shell.text,Align::Center);
                if(Height(box)>52.f&&valid[k]){
                    float f=k==Network?value[k]/(std::max)(m.downHist.Max(),65536.f):value[k];
                    const float by=box.bottom-6;
                    c.Line({x+2,by},{x+lane-5,by},p.shell.track,2);
                    if(f>.005f)c.Line({x+2,by},{x+2+(lane-7)*std::clamp(f,0.f,1.f),by},p.shell.accentHi,2);
                }
            }
        }else{
            // Visible copy adds state, not definitions of familiar controls.
            // Search metadata still retains the descriptive terms for discovery.
            std::wstring detail;
            if(controls){
                if(a.cmd==Wifi)detail=!m.radios.HasWifi()?L"Unavailable":!m.radios.WifiOn()?L"Off":m.net.ssid.empty()?L"On":m.net.ssid;
                else if(a.cmd==Bluetooth)detail=!m.radios.HasBt()?L"Unavailable":m.radios.BtOn()?L"On":L"Off";
                else if(a.cmd==M::kPgNetwork)detail=m.net.online?L"Connected":L"Offline";
                else if(a.cmd==Mic)detail=m.micMuted?L"Muted":L"On";
                else if(a.cmd==Quiet||a.cmd==Awake)detail=active?L"On":L"Off";
            }else detail=active?L"On":L"";
            if(Row(p,100+indices[i],box,a.icon,a.name,detail,active)){
                if(controls&&a.cmd==M::kPgSystem)p.wantPage=M::kPgSystem;
                else Run(m,a.cmd);
            }
        }
    }
    if (controls) {
        auto foot = Rect(r.right-std::min(Width(r),178.f), r.bottom - 35, std::min(Width(r),178.f), 32);
        if (Row(p, 390, foot, glyph::Power, L"System actions", L"")) m.covePage = M::kPgLaunch;

        return;
    }
    Rule(p, {r.left, r.bottom - footer, r.right, r.bottom - footer});
    float y = r.bottom - 36;
    if (Chip(p, 300, Rect(r.left, y, 105, 32), L"Edit tabs")) Run(m, Nav);
    if (Chip(p, 301, Rect(r.left + 112, y, 106, 32), L"Quick tiles")) m.studioAsk = M::kStudioTiles;
    if (!tall && Chip(p, 303, Rect(r.left + 225, y, 100, 32), L"Themes")) {
        m.covePage = M::kPgFind;
        m.coveMessage = L"themes";
    }
    if (!m.contextualIsland && Chip(p, 302, Rect(r.right - 130, y, 130, 32), L"Float a widget")) {
        m.covePage = M::kPgFind;
        m.coveMessage = L"float";
    }
}

static std::vector<Action> LandingActions(){
    return {apps[0],apps[1],apps[4],{glyph::Bell,L"Alarm",L"Schedule a reminder",Tab+3},
        {find_visual::CoveSetting().icon,L"Settings",L"Cove settings",Settings}};
}
static std::vector<int> LandingIds(const M& m){
    std::vector<int> ids;
    for(const auto& a:LandingActions())ids.push_back(a.cmd);
    for(const auto& recent:m.coveFindHistory.Entries())ids.push_back(recent.id);
    ids.push_back(find_history::kBrowse);ids.push_back(find_history::kThemes);
    if(!m.coveFindHistory.Entries().empty())ids.push_back(find_history::kClear);
    return ids;
}
static void ReplayFind(M& m,const S& query){
    m.fieldEdit=query;m.field=M::kFieldCommand;m.findEdit={};
    m.indexedFind.Invalidate();m.coveFindLaunch.reset();
    m.coveFindSelection=-1;m.coveFindIds.clear();m.coveResult=0;m.coveFindScroll=0;
    m.coveFindUnavailable=false;m.coveMessage.clear();m.coveFindReplayPending=true;
}
static int ActionRank(const ranking::Query& q,const Action& a){
    if(a.cmd==Settings){
        if(q.query.folded==L"s"||q.query.folded==L"settings")return ranking::Exact;
    }
    const std::wstring_view alias=a.cmd==Wifi?L"wifi":a.cmd==Scene1?L"meeting mode":L"";
    const int primary=q.Match(a.name,a.detail,alias);
    if(a.cmd>=FirstPalette&&q.query.folded.starts_with(L"theme "))
        return (std::min)(primary,ranking::Query(q.query.folded.substr(6)).Match(a.name,a.detail));
    return primary;
}
static std::vector<Action> Matches(const S &raw, const M& m) {
    auto allowed=[&](int cmd){
        return (cmd!=M::kPgCapture || m.CaptureEnabled()) &&
               (cmd!=M::kPgGames || m.GameEnabled()) &&
               (!m.contextualIsland || (cmd!=Nav && cmd!=static_cast<int>(Tab)+static_cast<int>(M::kTabTodo))) &&
               (cmd!=Pause || m.timerOn) && (cmd!=EndScene || SceneActive());
    };
    std::vector<Action> found;
    if(indexed::ExplicitFile(raw)||indexed::LocalPath(indexed::QueryView(raw)))return found;
    const ranking::Query q(Clean(raw));
    const bool browse=q.query.folded==L"all commands";
    if(q.query.folded.empty()){
        return LandingActions();
    }
    auto add=[&](const Action& a){
        if(allowed(a.cmd)&&(browse||ActionRank(q,a)<ranking::Missing)&&
            std::none_of(found.begin(),found.end(),[&](const auto& hit){return hit.cmd==a.cmd;}))found.push_back(a);
    };
    for(int i=0;i<PaletteCount;++i){
        const auto& v=palettes[i];
        Action a{glyph::Sparkle,v.name,v.detail,FirstPalette+i};
        if(PaletteQuery(q.query.folded))found.push_back(a);else if(!browse)add(a);
    }
    if(PaletteQuery(q.query.folded))return found;
    for(const auto& a:apps)add(a);
    for(const auto& a:devices)add(a);
    for(const auto& a:extras)add(a);
    return found;
}
static Request FindParse(const S& raw){
    if(indexed::ExplicitFile(raw))return {Kind::Unrecognized,0,{}};
    return Parse(raw);
}
static bool FindIndexQuery(const S& raw,const Request& request){
    if(request.kind!=Kind::Unrecognized||!indexed::Eligible(indexed::QueryView(raw)))return false;
    const auto q=Lower(Clean(raw));
    return !PaletteQuery(q)&&q!=L"all commands";
}
static std::vector<ranking::Row> RankedFindRows(const S& raw,const std::vector<Action>& list,const std::shared_ptr<const indexed::Result>& files,const M& m){
    using namespace ranking;
    const Query q(indexed::QueryView(raw));
    std::vector<ranking::Row> rows;rows.reserve(list.size()+(files?files->hits.size():0));
    for(size_t i=0;i<list.size();++i){
        const auto& a=list[i];
        rows.push_back({{ActionRank(q,a),a.cmd>=FirstPalette?Category::Theme:Category::Action,
            indexed::Fold(a.name),a.cmd},i,false});
    }
    if(files)for(size_t i=0;i<files->hits.size();++i){
        const auto& h=files->hits[i];
        const int id=indexed::kFirstId+(h.row<0?static_cast<int>(i):h.row);
        const auto category=h.target==indexed::Target::Setting?Category::Setting:h.application?Category::App:Category::File;
        const auto score=q.Match(h.name,{}, {},category==Category::File);
        rows.push_back({{score==Missing?Weak:score,category,indexed::Fold(h.name),id},i,true});
    }
    if(!indexed::ExplicitFile(raw)&&!indexed::LocalPath(indexed::QueryView(raw))&&
        !q.query.folded.empty()&&q.query.folded!=L"all commands"&&!PaletteQuery(q.query.folded)){
        for(size_t i=0;i<m.coveFindWebIdentities.size();++i){
            const int id=kFirstWebsiteId+static_cast<int>(i);
            if(const auto* link=ResolveWebsite(m.coveFindWebIdentities,m.launchLinks,id)){
                const auto score=q.Match(link->name);
                if(score<Missing)rows.push_back({{score,Category::Website,indexed::Fold(link->name),id},i,false,true});
            }
        }
    }
    // Explicit providers keep all results supplied by that provider, and theme
    // grid / command browsing retains the established enumeration order.
    if(!q.query.folded.empty()&&q.query.folded!=L"all commands"&&!PaletteQuery(q.query.folded))
        std::sort(rows.begin(),rows.end(),[](const auto& a,const auto& b){return a.key<b.key;});
    return rows;
}
static bool SameFindQuery(const M& m){return m.coveFindSelection>=0&&m.coveFindQuery==m.fieldEdit&&m.coveFindVisit==m.pageVisit;}
static void FindUnavailable(M& m){
    m.coveFindUnavailable=true;
    m.coveMessage=L"Result is no longer available. Choose another result.";
}
void Submit(M &m) {
    if(m.coveFindReplayPending)return; // only arm a replay after its new results are drawn
    if(Clean(m.fieldEdit).empty()){
        if(!SameFindQuery(m)||m.coveFindIds.empty())return;
        const auto ids=LandingIds(m);
        const int index=ResolveFindCommand(m.coveFindIds,ids,m.coveResult,m.coveFindUnavailable);
        if(index<0)return;
        const int id=ids[static_cast<size_t>(index)];
        if(id==find_history::kClear){
            m.coveFindHistory.Clear();m.coveFindSelection=-1;m.coveFindIds.clear();m.coveResult=0;m.coveFindScroll=0;
        }else if(id==find_history::kBrowse)ReplayFind(m,L"all commands");
        else if(id==find_history::kThemes)ReplayFind(m,L"themes");
        else if(const auto* hit=m.coveFindHistory.Find(id))ReplayFind(m,hit->query);
        else Run(m,id); // curated shortcut, no query to record
        return;
    }
    auto req = FindParse(m.fieldEdit);
    switch (req.kind) {
    case Kind::Value:
        m.coveMessage = sys::CopyText(req.text) ? L"Result copied" : L"Clipboard busy";
        return;
    case Kind::Timer:
        m.StartTimer(req.value);
        Tool(m, M::kTabTimer);
        break;
    case Kind::Focus:
        m.StartFocus(req.value / 60, 5);
        Tool(m, M::kTabFocus);
        break;
    case Kind::Task:
        if (m.todos.size() >= M::kMaxTodos) {
            m.coveMessage = L"Your list is full";
            return;
        }
        m.todos.push_back({req.text});
        m.SaveTodos();
        if(m.contextualIsland)m.covePage=M::kPgToday;
        else Tool(m, M::kTabTodo);
        break;
    case Kind::Note:
        if (!m.shelf.AddQuickNote(req.text)) {
            m.coveMessage = L"Could not add this note";
            return;
        }
        m.shelfQuery.clear();
        m.nowNotes=true;m.nowRemoveNote=0;m.covePage = M::kPgHome;
        break;
    case Kind::Brightness:
        if (m.brightPct < 0) {
            m.coveMessage = L"Brightness is unavailable on this display";
            return;
        }
        m.SetBright(req.value / 100.f);
        m.covePage = M::kPgControls;
        break;
    case Kind::Volume:
        m.SetVol(req.value / 100.f);
        m.covePage = M::kPgHome;
        break;
    case Kind::Invalid:
        return;
    default: {
        auto list=Matches(m.fieldEdit,m);
        const bool same=SameFindQuery(m);
        const auto files=FindIndexQuery(m.fieldEdit,req)?m.indexedFind.Snapshot(m.fieldEdit):nullptr;
        const auto rows=RankedFindRows(m.fieldEdit,list,files,m);
        const auto ids=ranking::Ids(rows);
        const int index=ResolveFindCommand(same?m.coveFindIds:std::vector<int>{},ids,m.coveResult,same&&m.coveFindUnavailable);
        if(index<0){
            if(same&&(!m.coveFindIds.empty()||m.coveFindUnavailable))FindUnavailable(m);
            return;
        }
        const auto& row=rows[static_cast<size_t>(index)];
        if(row.website){
            if(!same||std::find(m.coveFindIds.begin(),m.coveFindIds.end(),row.key.id)==m.coveFindIds.end())return;
            const auto* link=ranking::ResolveWebsite(m.coveFindWebIdentities,m.launchLinks,row.key.id);
            if(link&&!m.coveFindLaunch&&!m.coveFindLaunching)
                m.coveFindLaunch=indexed::LaunchRequest{{link->url,link->name,false,false,indexed::Target::Website},
                    m.fieldEdit,m.pageVisit,row.key.id};
            return;
        }
        if(row.external){
            // An index result may only launch after it was rendered for this exact
            // query and visit. Never execute a newly arrived result on a stale Enter.
            const int id=ids[static_cast<size_t>(index)];
            if(!same||!files||std::find(m.coveFindIds.begin(),m.coveFindIds.end(),id)==m.coveFindIds.end())return;
            if(!m.coveFindLaunch&&!m.coveFindLaunching)
                m.coveFindLaunch=indexed::LaunchRequest{files->hits[row.source],m.fieldEdit,m.pageVisit,id};
            return;
        }
        const auto a=list[row.source];
        const S query=m.fieldEdit;
        Run(m, a.cmd);
        // Only actions with a confirmed navigation/sheet outcome. No toggles,
        // failed pin operations or spoken/free-form commands enter history.
        if(a.cmd<M::kPageIds||(a.cmd>=Tab&&a.cmd<FirstPalette)||
            (a.cmd==Settings&&m.settingsOpen)||(a.cmd==Wifi&&m.wifiOpen)||
            (a.cmd==Bluetooth&&m.btOpen)||(a.cmd==Calendar&&m.calOpen)||(a.cmd==Mixer&&m.mixerOpen))
            m.coveFindHistory.Record(query,a.name,find_history::Source::Command);
        if (m.covePage < 0 && m.coveMessage.empty())
            m.coveMessage = S(a.name) + L"  ·  Done";
        return;
    }
    }
    m.field = M::kFieldNone;
    m.fieldEdit.clear();
}
static void FindField(PageCtx& p,R field,bool active) {
    auto& m=p.m;auto& ui=p.ui;const auto& t=p.shell;
    auto& edit=m.findEdit;
    const auto& text=m.fieldEdit;
    const auto id=Ui::Id("cv.command");
    const auto hit=ui.Button(id,field);ui.Name(L"Find",text);
    if(hit.clicked){
        m.field=M::kFieldCommand;active=true;
        m.coveMessage.clear();p.wantFindFocus=true;
    }
    const R clip=Rect(field.left+45,field.top,Width(field)-60,Height(field));
    text_entry::Draw(ui,t,id,clip,text,edit,active,L"Search apps, files and settings",Weight::Regular,16.f);
}
static void FindLanding(PageCtx& p){
    auto& m=p.m;auto& ui=p.ui;auto& c=ui.C();const auto& t=p.shell;const auto r=p.area;
    const auto shortcuts=LandingActions();
    auto ids=LandingIds(m);
    const auto& recent=m.coveFindHistory.Entries();
    const R view{r.left,r.top+82,r.right,r.bottom-38};
    if(Height(view)<=1)return;
    FindLandingLayout layout{FindLandingLayout::Columns(Width(view)-14),static_cast<int>(recent.size()),Height(view)};
    m.coveResultCols=layout.cols;
    if(!m.coveFindIds.empty()){
        const int mapped=ResolveFindCommand(m.coveFindIds,ids,m.coveResult);
        m.coveResult=mapped<0?0:mapped;
    }
    m.coveFindIds=std::move(ids);
    m.coveResult=std::clamp(m.coveResult,0,layout.Count()-1);
    if(m.coveFindSelection!=m.coveResult){
        const float reveal=layout.Reveal(m.coveFindScroll,m.coveResult);
        // A keyboard-selected recent item must have a visible hit target on
        // this frame, even when the taller footer shortens the viewport.
        if(std::fabs(reveal-m.coveFindScroll)>.01f)ui.Snap(Ui::Id("cv.find.scroll"),reveal);
        m.coveFindScroll=reveal;
    }
    m.coveFindScroll=layout.Clamp(m.coveFindScroll);
    const float before=m.coveFindScroll;
    const float wheel=ui.Wheel({-100000.f,-100000.f,100000.f,100000.f});
    if(wheel!=0&&layout.MaxScroll()>1.f){m.coveFindScroll=layout.Clamp(before-wheel*48);ui.NoteScroll(Ui::Id("cv.find.scroll")^0x7b8b1d31u);}
    float off=sheet::Scroll(ui,"cv.find.scroll",m.coveFindScroll,view,layout.Content(),false);
    if(std::fabs(m.coveFindScroll-before)>.01f){
        m.coveResult=layout.InView(m.coveResult,m.coveFindScroll);
        ui.Snap(Ui::Id("cv.find.scroll"),m.coveFindScroll);off=m.coveFindScroll;
    }
    m.coveFindSelection=m.coveResult;
    const float usable=Width(view)-(layout.MaxScroll()>1.f?14.f:0.f),step=(std::min)(usable,430.f)/layout.cols;
    int chosen=-1;
    auto hitRect=[&](R box){return R{box.left,(std::max)(view.top,box.top),box.right,(std::min)(view.bottom,box.bottom)};};
    c.PushClip(view);
    for(int i=0;i<FindLandingLayout::shortcuts;++i){
        const auto& a=shortcuts[static_cast<size_t>(i)];
        const int rowCount=(std::min)(layout.cols,FindLandingLayout::shortcuts-(i/layout.cols)*layout.cols);
        const float inset=(std::max)(0.f,(usable-rowCount*step)/2.f);
        const R box=Rect(view.left+inset+(i%layout.cols)*step+2,view.top+layout.Top(i)-off+2,step-4,FindLandingLayout::quickH-4);
        const auto hit=hitRect(box);if(Height(hit)<=0)continue;
        auto action=ui.Button(Ui::Id("cv.action",800+a.cmd),hit);ui.Name(a.name);
        const bool selected=m.coveResult==i;
        if(selected||action.hover)c.Fill(box,8,t.accent.Alpha(selected?.13f:.07f));
        if(selected)c.Stroke(box,8,t.accent.Alpha(.5f),1);
        c.Icon(a.icon,{(box.left+box.right)/2,box.top+13},18,selected?t.accentHi:t.textDim);
        c.Text(a.name,Rect(box.left+1,box.top+24,Width(box)-2,18),Weight::Medium,11.5f,selected?t.accentHi:t.text,Align::Center);
        if(action.clicked)chosen=i;
    }
    if(recent.empty()){
        c.Text(L"Recent searches appear here after opening a result.",Rect(view.left+5,view.top+layout.HeaderTop()-off,usable-10,32),
            Weight::Regular,11.5f,t.textDim);
    }else{
        const R header=Rect(view.left+5,view.top+layout.HeaderTop()-off,usable-10,FindLandingLayout::headerH);
        c.Text(L"Recent searches (this session)",Rect(header.left,header.top,Width(header)-55,Height(header)),Weight::Medium,11.5f,t.textDim);
        const R clear=Rect(header.right-52,header.top,52,Height(header));
        if(Height(hitRect(clear))>0){
            auto hit=ui.Button(Ui::Id("cv.find.clear"),hitRect(clear));ui.Name(L"Clear recent searches");
            const bool selected=m.coveResult==layout.ClearIndex();
            if(selected||hit.hover)c.Fill(clear,7,t.cardHi);
            c.Text(L"Clear",clear,Weight::Medium,11.5f,selected?t.accentHi:t.textDim,Align::Center);
            if(hit.clicked)chosen=layout.ClearIndex();
        }
        for(int j=0;j<layout.recent;++j){
            const int i=FindLandingLayout::shortcuts+j;
            const auto& e=recent[static_cast<size_t>(j)];
            const R box=Rect(view.left+2,view.top+layout.Top(i)-off+1,usable-4,FindLandingLayout::recentH-2);
            const auto hit=hitRect(box);if(Height(hit)<=0)continue;
            const auto id=Ui::Id("cv.find.recent",e.id);
            auto action=ui.Button(id,hit);ui.MarkText(id);ui.Name(L"Search again",e.query);
            const bool selected=m.coveResult==i;
            if(selected||action.hover)c.Fill(box,8,t.accent.Alpha(selected?.12f:.06f));
            c.Icon(glyph::Schedule,{box.left+16,(box.top+box.bottom)/2},15,t.textDim);
            c.TextOnce(e.query,Rect(box.left+34,box.top,Width(box)-38,Height(box)),Weight::Regular,12.5f,selected?t.accentHi:t.text);
            if(action.clicked)chosen=i;
        }
    }
    c.PopClip();sheet::Fades(ui,t,"cv.find.scroll",view,off,layout.Content());
    const float y=r.bottom-35;
    const float allW=(std::min)(115.f,Width(r)*.5f),themeW=(std::min)(150.f,Width(r)-allW-6);
    if(Chip(p,990,Rect(r.left,y,allW,32),L"All commands",m.coveResult==layout.BrowseIndex()))chosen=layout.BrowseIndex();
    if(w::Chip(ui,t,Ui::Id("cv.chip",991),Rect(r.right-themeW,y,themeW,32),L"Themes",m.coveResult==layout.ThemesIndex(),glyph::Palette))chosen=layout.ThemesIndex();
    if(chosen>=0){
        m.coveResult=chosen;m.coveFindNavigated=true;m.coveFindUnavailable=false;
        Submit(m);if(m.coveFindReplayPending)p.wantFindFocus=true;ui.Wake();
    }
}
static void Search(PageCtx &p) {
    auto &m = p.m;
    auto &t = p.shell;
    auto &c = p.ui.C();
    auto r = p.area;
    m.coveResultCols = 1;
    bool active = m.field == M::kFieldCommand;
    if (active && (m.coveMessage == L"float" || m.coveMessage == L"themes")) {
        m.fieldEdit = m.coveMessage;
        m.findEdit={};
        m.coveMessage.clear();
    }
    if(!SameFindQuery(m)){
        if(m.coveFindSelection>=0&&m.coveFindQuery!=m.fieldEdit)m.findEdit={};
        m.coveFindNavigated=false;
        m.coveFindQuery=m.fieldEdit;m.coveFindVisit=m.pageVisit;
        m.coveFindSelection=0;m.coveFindScroll=0;m.coveFindIds.clear();m.coveFindUnavailable=false;
        m.coveFindWebIdentities.clear();
        p.ui.Snap(Ui::Id("cv.find.scroll"),0);
    }
    const auto req=FindParse(m.fieldEdit);
    const bool indexQuery=FindIndexQuery(m.fieldEdit,req);
    if(indexQuery&&m.notify)m.indexedFind.Request(m.fieldEdit,m.notify,WM_APP_INDEXEDFIND);
    else m.indexedFind.Invalidate();
    const auto files=indexQuery?m.indexedFind.Snapshot(m.fieldEdit):nullptr;
    R field = Rect(r.left, r.top, Width(r), 46);
    c.Fill(field, 15, t.track);
    c.Stroke(field, 15, active ? t.accent : t.line, 1);
    c.Icon(glyph::Search, {r.left + 23, r.top + 23}, 21, t.textDim);
    FindField(p,field,active);
    m.coveFindReplayPending=false;
    if (PaletteQuery(Lower(Clean(m.fieldEdit)))) {
        c.Text(narrow(r) ? L"Choose a theme" : L"Choose a theme     ·     ↑ ↓  Select       Enter  Apply",
               Rect(r.left + 8, r.top + 48, Width(r) - 16, 30), Weight::Regular, 12, t.textDim);
        PaletteGrid(p);
        return;
    }
    const auto sourceMode=indexed::SearchMode(m.fieldEdit);
    const S hint=files&&(files->status==indexed::Status::Pending||files->filesPending)?
        (sourceMode==indexed::Mode::Apps?L"Finding installed apps…":
         sourceMode==indexed::Mode::Recent?L"Finding matching recent files…":
         sourceMode==indexed::Mode::Settings?L"Finding settings…":L"Searching Windows index…"):
        files&&(files->status==indexed::Status::Unavailable||files->indexUnavailable)?L"Windows index unavailable • local commands remain":
        sourceMode==indexed::Mode::Apps?L"Apps":
        sourceMode==indexed::Mode::Settings?L"Windows settings":
        sourceMode==indexed::Mode::Recent?L"Recent files":
        indexQuery?(indexed::LocalPath(indexed::QueryView(m.fieldEdit))?L"Local path":
            sourceMode==indexed::Mode::Literal?L"Literal filename search":sourceMode==indexed::Mode::Files?L"Files":
            files&&files->appsPending?L"Checking installed apps…":L""):
        indexed::ExplicitFile(m.fieldEdit)?L"Enter at least 3 characters":
        m.fieldEdit.empty()?L"a: Apps     s: Settings     f: Files     r: Recent":L"";
    c.Text(m.coveMessage.empty() ? hint : m.coveMessage,
           Rect(r.left + 8, r.top + 48, Width(r) - 18, 30), Weight::Regular, 12, t.textDim);
    if (req.kind == Kind::Value) {
        c.Text(req.text, Rect(r.left + 8, r.top + 88, Width(r) - 110, 65), Weight::Medium, 28, t.text);
        if (Chip(p, 621, Rect(r.right - 90, r.top + 104, 86, 34), L"Copy", true))
            Submit(m);
        return;
    }
    if (req.kind != Kind::Unrecognized) {
        S label = req.kind == Kind::Task ? L"Add task" : req.kind == Kind::Note ? (m.shelf.Keep() ? L"Save quick note" : L"Add note until Cove closes") : req.text;
        S detail = req.kind == Kind::Timer || req.kind == Kind::Focus ? fmt::Clock(req.value)
                   : (req.kind == Kind::Task || req.kind == Kind::Note) ? req.text
                                                                      : L"";
        if (Row(p, 750, Rect(r.left, r.top + 85, Width(r), 60), glyph::Rocket, label, detail, req.kind != Kind::Invalid))
            Submit(m);
        return;
    }
    if(Clean(m.fieldEdit).empty()){FindLanding(p);return;}
    auto list=Matches(m.fieldEdit,m);
    if(!indexed::ExplicitFile(m.fieldEdit)&&!indexed::LocalPath(indexed::QueryView(m.fieldEdit)))
        ranking::RefreshWebsites(m.coveFindWebIdentities,m.launchLinks);
    auto rows=RankedFindRows(m.fieldEdit,list,files,m);
    const bool pointerBusy=p.ui.In().pressed||p.ui.In().down||p.ui.In().released;
    if(pointerBusy&&!m.coveFindIds.empty())ranking::PreserveShown(rows,m.coveFindIds);
    auto currentIds=ranking::Ids(rows);
    // Keyboard may have stepped the previous result index before this frame.
    // Resolve against the last displayed IDs before replacing that snapshot.
    if(!m.coveFindUnavailable&&!m.coveFindIds.empty()){
        const int mapped=ResolveFindCommand(m.coveFindIds,currentIds,m.coveResult);
        if(mapped<0){FindUnavailable(m);p.ui.Wake();}
        else if(!m.coveFindNavigated&&!pointerBusy&&m.coveResult==0&&mapped>0){
            // Promote a better result only before deliberate navigation.
            m.coveResult=0;
        }else m.coveResult=mapped;
    }
    m.coveFindIds=std::move(currentIds);
    int size=static_cast<int>(m.coveFindIds.size());
    if (!size) {
        const S query=Lower(Clean(m.fieldEdit));
        const bool translate=query==L"translate"||query==L"translation"||query==L"translator";
        const S label=translate?L"Text translation is not available in Cove.":
            files&&(files->status==indexed::Status::Pending||files->appsPending||files->filesPending)?L"Searching…":
            files&&files->status==indexed::Status::Unavailable?L"No command matches. Windows Search is unavailable.":
            indexQuery?L"No matching results":
            indexed::ExplicitFile(m.fieldEdit)?L"Type a filename":L"No matches";
        c.Text(label, Rect(r.left + 8, r.top + 88, Width(r) - 16, 35), Weight::Regular, 14, t.text);
        if(translate)c.Text(L"Keyboard language changes your input language only.",Rect(r.left+8,r.top+122,Width(r)-16,24),Weight::Regular,11.5f,t.textDim);
        return;
    }
    const int cols = narrow(r) ? 1 : 2;
    m.coveResultCols = cols;
    const R view{r.left,r.top+82,r.right,r.bottom-28};
    if(Height(view)<=1.f)return;
    const FindResultsLayout layout{size,cols,Height(view)};
    m.coveResult=layout.ClampIndex(m.coveResult);
    if(m.coveFindSelection!=m.coveResult)
        m.coveFindScroll=layout.Reveal(m.coveFindScroll,m.coveResult);
    m.coveFindScroll=layout.ClampScroll(m.coveFindScroll);
    const float before=m.coveFindScroll;
    const uint32_t railId=Ui::Id("cv.find.scroll")^0x7b8b1d31u;
    const R rail{view.right-9,view.top+5,view.right,view.bottom-5};
    // Find owns vertical wheel input anywhere in its drawer; the native
    // handler never gives it to the page rail. Keep the actual pointer for
    // hit-tests, and leave scrollbar drag behavior to the shared slider.
    const float wheel=p.ui.Wheel({-100000.f,-100000.f,100000.f,100000.f});
    const bool manualScroll=wheel!=0||
        p.ui.IsActive(railId)||(p.ui.In().pressed&&Inside(rail,p.ui.In().pressPos));
    if(manualScroll)m.coveFindNavigated=true;
    if(wheel!=0&&layout.MaxScroll()>1.f){
        m.coveFindScroll=layout.ClampScroll(m.coveFindScroll-wheel*60.f);
        p.ui.NoteScroll(railId);
    }
    float off=sheet::Scroll(p.ui,"cv.find.scroll",m.coveFindScroll,view,layout.Content(),false);
    // A manual scroll must never leave Enter armed on a hidden command.
    // Drag and wheel share one continuous coordinate; no paged results.
    if(std::fabs(m.coveFindScroll-before)>.01f){
        m.coveResult=layout.SelectionInView(m.coveResult,m.coveFindScroll);
        if(m.coveFindUnavailable&&manualScroll){m.coveMessage.clear();m.coveFindUnavailable=false;}
        p.ui.Snap(Ui::Id("cv.find.scroll"),m.coveFindScroll);
        off=m.coveFindScroll;
    }
    m.coveFindSelection=m.coveResult;
    const auto visible=layout.Visible(off);
    int firstIcon=files?static_cast<int>(files->hits.size()):0,endIcon=0;
    for(int i=visible.first;i<visible.end;++i)if(rows[static_cast<size_t>(i)].external){
        const int at=static_cast<int>(rows[static_cast<size_t>(i)].source);
        firstIcon=(std::min)(firstIcon,at);endIcon=(std::max)(endIcon,at+1);
    }
    float findDpiX=96.f,findDpiY=96.f;
    c.Target()->GetDpi(&findDpiX,&findDpiY);
    find_art::Visible(files,firstIcon,endIcon,m.notify,WM_APP_INDEXEDFIND,(std::max)(findDpiX,findDpiY));
    const float step=(Width(view)-(layout.MaxScroll()>1.f?14.f:0.f))/cols;
    int chosen=-1;
    c.PushClip(view);
    for(int i=visible.first;i<visible.end;++i){
        R box=Rect(view.left+(i%cols)*step+2,view.top+(i/cols)*FindResultsLayout::rowH-off+2,step-5,FindResultsLayout::rowH-5);
        R hit{box.left,(std::max)(box.top,view.top),box.right,(std::min)(box.bottom,view.bottom)};
        if(Height(hit)<=0)continue;
        c.Fill(box,10,t.card);
        const bool selected=!m.coveFindUnavailable&&i==m.coveResult;
        c.Stroke(box,10,selected?t.accent.Alpha(.55f):t.hairTop.Alpha(.55f),1);
        const auto& row=rows[static_cast<size_t>(i)];
        if(row.website){
            const auto& link=m.coveFindWebIdentities[row.source];
            ID2D1Bitmap* logo=launch::art::Bitmap(c,link.icon);
            if(!logo)if(const auto* mark=launch::BundledAiMark(launch::Host(link.url),link.icon))logo=launch::art::Bitmap(c,*mark);
            const bool plate=theme::Luma(t.card)<.2f&&launch::OwnerAiNeedsPlate(launch::Host(link.url),link.icon);
            if(Row(p,800+row.key.id,box,glyph::OpenNew,link.name,L"Website shortcut",selected,&hit,logo,plate))chosen=i;
        }else if(!row.external){
            const auto& a=list[row.source];
            if(Row(p,800+a.cmd,box,a.cmd==Settings?find_visual::CoveSetting().icon:a.icon,a.name,a.detail,selected,&hit))chosen=i;
        }else if(files){
            const auto& file=files->hits[row.source];
            // Show only the result type; a path appears solely to distinguish
            // duplicate file names, not as a long noisy subtitle on every row.
            const auto visual=file.target==indexed::Target::Setting?find_visual::WindowsSetting():file.application?find_visual::App(file.path):find_visual::File(file.name,file.directory,file.target==indexed::Target::Recent);
            S label=visual.label;
            const bool duplicate=!file.application&&file.target!=indexed::Target::Setting&&std::count_if(files->hits.begin(),files->hits.end(),[&](const auto& other){
                return _wcsicmp(other.name.c_str(),file.name.c_str())==0;
            })>1;
            if(duplicate&&!file.application&&file.target!=indexed::Target::Setting){
                auto slash=file.path.find_last_of(L'\\');
                if(slash!=S::npos)label+=L" • "+file.path.substr(0,slash);
            }
            if(Row(p,800+m.coveFindIds[static_cast<size_t>(i)],box,visual.icon,(file.application&&S(visual.label)==L"Windows Settings app")?S(L"Windows Settings"):file.name,label,selected,&hit,find_art::Bitmap(c,file)))chosen=i;
        }
    }
    c.PopClip();
    sheet::Fades(p.ui,t,"cv.find.scroll",view,off,layout.Content());
    if(chosen>=0){m.coveFindNavigated=true;m.coveResult=chosen;if(m.coveFindUnavailable)m.coveMessage.clear();m.coveFindUnavailable=false;Submit(m);return;}
    const float y=r.bottom-25;
    c.Text(std::to_wstring(visible.first+1)+L"-"+std::to_wstring(visible.end)+L" of "+std::to_wstring(size),
        Rect(r.right-110,y,106,25),Weight::Regular,11.5f,t.textDim,Align::Right);
}
void Page(PageCtx &p, int id) {
    switch (id) {
    case M::kPgHome:
        Now(p);
        break;
    case M::kPgToday:
        Today(p);
        break;
    case M::kPgControls:
        Grid(p, true);
        break;
    case M::kPgLaunch:
        DrawSystemActions(p);
        break;
    case M::kPgScenes:
        Scenes(p);
        break;
    case M::kPgLinks:
        DrawLaunchLinks(p);
        break;
    case M::kPgFind:
        Search(p);
        break;
    }
}
} // namespace cove
