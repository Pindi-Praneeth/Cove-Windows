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
static bool Row(PageCtx &p, int id, R r, int icon, const S &name, const S &sub = L"", bool on = false, const R* hitR = nullptr) {
    auto &c = p.ui.C();
    auto &t = p.shell;
    auto h = p.ui.Button(Ui::Id("cv.action", id), hitR ? *hitR : r);
    p.ui.Name(name, sub);
    float hot = p.ui.Smooth(Ui::Id("cv.hot", id), h.hover ? 1.f : 0, 19);
    if (hot > 0.005f || on)
        c.Fill(r, 8, t.accent.Alpha((on ? .11f : 0) + .08f * hot));
    c.Icon(icon, {r.left + 18, cy(r)}, 18, on ? t.accentHi : t.textDim.Mix(t.accentHi, hot), on);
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
int Header(PageCtx &p, int page,const D2D1_RECT_F* railArea,float railMix) {
    auto &c = p.ui.C();
    auto &m = p.m;
    auto &t = p.shell;
    R r = p.area;
    bool slim = narrow(r);
    const bool compact=Height(r)<46.f;
    int dest = -1;
    float y = cy(r), x = r.left, right = r.right;
    if (m.contextualIsland) {
        bool sides = m.SideNavigation(Width(r)+28);
        const float mix=railArea?anim::SoftStep(railMix):(sides?1.f:0.f);
        // Six permanent destinations, three on each side of the command island.
        static const int ids[] = {M::kPgHome, M::kPgToday, M::kPgShelf,
                                  M::kPgControls, M::kPgClassic, M::kPgScenes};
        const float gearW = slim ? 30.f : 44.f;
        const float centerW = slim ? 34.f : 126.f;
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
            auto hit = p.ui.Button(Ui::Id("cv.nav", id), box);
            bool on = active == id;
            p.ui.Mark(Ui::Role::Toggle, on);
            p.ui.Name(M::PageName(id));
            if (hit.clicked) dest = m.PrimaryTarget(id);
            if (on || hit.hover) c.Fill(box, 11, on ? t.accent.Alpha(.14f) : t.card);
            const bool labels = (mix>.01f||!compact)&&Width(box)>=60.f;
            auto ink = on ? t.accentHi : t.textDim;
            const float textWidth=c.Measure(M::PageName(id),Weight::Medium,11.f);
            const bool inlineLabel=mix<=.01f&&compact&&textWidth+25.f<=Width(box)-4.f;
            if(inlineLabel){
                const float startX=mid-(textWidth+23.f)/2;
                c.Icon(M::PageGlyph(id),{startX+9.f,iconY},18.f,ink,on);
                c.Text(M::PageName(id),Rect(startX+23.f,iconY-10.f,textWidth+1.f,20.f),Weight::Medium,11.f,ink,Align::Center);
            }else{
                c.Icon(M::PageGlyph(id), {mid, iconY - (labels ? 7.f : 0.f)}, compact?18.f:20.f, ink, on);
                if (labels) c.Text(M::PageName(id), Rect(box.left+2, iconY+5.f, Width(box)-4.f, 16), Weight::Medium, mix>.01f?10.5f:11.f, ink, Align::Center);
            }
            if (on) c.Fill(Rect(mid - 9, box.bottom - 3, 18, 2), 1.f, t.accent);
        }
        const float normalMid=r.left+groupW+centerW/2;
        float mid=normalMid+((r.left+r.right)/2-normalMid)*mix;
        if(mix>.001f)c.Text(M::PageName(page),Rect(r.left+4,y-13,groupW-12,26),Weight::Semi,17,t.text.Alpha(mix));
        if(railArea&&mix>.001f){
            c.Line({railArea->left+SideRailInset,railArea->top+8},{railArea->left+SideRailInset,railArea->bottom-8},t.line.Alpha(mix),1,false);
            c.Line({railArea->right-SideRailInset,railArea->top+8},{railArea->right-SideRailInset,railArea->bottom-8},t.line.Alpha(mix),1,false);
        }
        const float findW=std::min(centerW-2,slim?32.f:102.f);
        const float findH=std::min(32.f,Height(r)-4.f);
        auto command = Rect(mid-findW/2,y-findH/2,findW,findH);
        auto hit = p.ui.Button(Ui::Id("cv.h", 2), command);
        p.ui.Name(L"Find commands (Ctrl+K)");
        c.Fill(command, 10, page == M::kPgFind ? t.accent.Alpha(.17f) : t.cardHi.Mix(t.track, hit.hover ? .7f : .25f));
        c.Stroke(command, 10, page == M::kPgFind ? t.accent : t.hairTop, 1);
        c.Icon(glyph::Search, {mid - (slim ? 0.f : 19.f), y}, 16, t.accentHi);
        if (!slim) c.Text(L"Find", Rect(mid - 6, y - 12, 39, 24), Weight::Medium, 13, t.text);
        if (hit.clicked) dest = M::kPgFind;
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
            c.Icon(M::PageGlyph(id), {mid, y}, compact?18.f:21.f, i == active ? t.accentHi : ink, i == active);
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
    static const int ids[]={M::kPgHome,M::kPgToday,M::kPgShelf,M::kPgControls,M::kPgClassic,M::kPgScenes};
    int active=Parent(page),dest=-1;
    if(page==M::kPgTools) active=p.m.toolTab==M::kTabTodo?M::kPgToday:M::kPgHome;
    if(page==M::kPgLaunch) active=M::kPgControls;
    const float step=60.f, top=r.top+5; // fixed target positions across every drawer tab
    for(int i=0;i<6;++i){
        float x=i<3?r.left:r.right-SideRailInset+4;
        auto box=Rect(x,top+(i%3)*step,SideRailInset-4,step-5);
        auto h=p.ui.Button(Ui::Id("cv.nav",ids[i]),box);
        bool on=active==ids[i];p.ui.Mark(Ui::Role::Toggle,on);p.ui.Name(M::PageName(ids[i]));
        if(h.clicked)dest=p.m.PrimaryTarget(ids[i]);if(on||h.hover)c.Fill(box,11,on?t.accent.Alpha(.14f):t.card);
        float mid=(box.left+box.right)/2;
        c.Icon(M::PageGlyph(ids[i]),{mid,(box.top+box.bottom)/2-7},20,on?t.accentHi:t.textDim,on);
        float labelSize=10.5f;
        const float room=Width(box)-8;
        if(c.Measure(M::PageName(ids[i]),Weight::Medium,labelSize)>room)labelSize=9.5f;
        c.Text(M::PageName(ids[i]),Rect(box.left+4,box.bottom-21,room,16),Weight::Medium,labelSize,on?t.accentHi:t.text,Align::Center);
        if(on){
            c.Fill(Rect(mid-9,box.bottom-3,18,2),1,t.accent);

        }
    }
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
static void Now(PageCtx &p) {
    auto &m = p.m;
    R r = p.area;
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
    c.Text(editing?L"Quick actions · choose up to four":L"Quick actions", Rect(r.left + 5, y + 1, Width(r) - 137, 27), Weight::Medium, 13, p.shell.textDim);
    if (w::IconBtn(p.ui, p.shell, Ui::Id("cv.chip",410), {r.right-18,y+14},28,editing?glyph::Check:glyph::Edit,16)) {
        if (editing && (m.field==M::kFieldQuickTimer || m.field==M::kFieldQuickFocus)) {
            m.CommitField();
        }
        if(!editing||(m.field!=M::kFieldQuickTimer&&m.field!=M::kFieldQuickFocus)){m.nowShortcutEdit=!editing;p.ui.Wake();}
    }
    p.ui.Name(editing ? L"Finish editing shortcuts" : L"Customize quick actions");
    if(!editing&&m.contextualIsland&&Chip(p,412,Rect(r.right-132,y+2,94,25),L"Widgets")){m.coveMessage=L"float";p.wantPage=M::kPgFind;}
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
                if (Chip(p, 460 + i, Rect(box.left + 5, bY, 26, 21), L"−")) {
                    if(m.field==kind)m.CommitField();
                    if(m.field!=kind)m.SetPref(mins,pref,std::max(1,mins-5));
                }
                MinutesField(p,Rect(box.left+32,bY,Width(box)-64,21),i==0?M::kFieldQuickTimer:M::kFieldQuickFocus,mins,max);
                if (Chip(p, 470 + i, Rect(box.right - 31, bY, 26, 21), L"+")) {
                    if(m.field==kind)m.CommitField();
                    if(m.field!=kind)m.SetPref(mins,pref,std::min(max,mins+5));
                }
            }
            continue;
        }
        if (i >= 4) {
            if(Row(p,400+i,box,icons[i],names[i])){
                if(i==4){p.wantClose=true;sys::OpenSnip();}
                else if(i==5)p.wantPage=M::kPgShelf;
                else if(i==6){
                    if(agendaAvailable){if(m.field!=M::kFieldTodo){m.field=M::kFieldTodo;m.fieldEdit.clear();}p.ui.Wake();}
                    else {p.wantPage=M::kPgToday;p.wantCompose=PageCtx::NewTask;} // tiny transition frame only
                }
                else {p.wantPage=M::kPgShelf;p.wantCompose=PageCtx::NewNote;}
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
    if (m.wx.valid)
        weather_credit::Link(p.ui, Ui::Id("cv.today.weather.credit"), Rect(a.right-detailW, a.bottom-17, detailW, 13), t.accentHi, true, 10.f, Align::Center);
    if (Chip(p, 55, Rect(a.right - detailW, a.bottom - 34, detailW, m.wx.valid ? 17.f : 30.f),
             m.wx.valid ? fmt::Temp(m.wx.tempC, m.fahr != 0) + L"  Forecast" : L"Weather")) {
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
                       {glyph::Coffee, L"Focus", L"Work and rest", Tab + 2},
                       {glyph::Bell, L"Alarms", L"Schedule a reminder", Tab + 3},
                       {glyph::Camera, L"Capture", L"Screenshots and video", M::kPgCapture},
                       {glyph::Watch, L"Stopwatch", L"Record laps", Tab + 1},
                       {glyph::BoxOn, L"Tasks", L"To-do list", Tab + 4},
                       {glyph::Pad, L"Games", L"Sessions and clips", M::kPgGames},
                       {glyph::Dashboard, L"Widgets", L"Personal workspace", M::kPgWidgets},
                       {glyph::Server, L"Servers", L"Availability checks", Tab + 5},
                       {glyph::Music, L"Media", L"Player and lyrics", M::kPgMedia}};
const Action extras[] = {{glyph::Dashboard, L"Dashboard", L"Live system status and session controls", M::kPgClassic},
                         {glyph::Overview, L"Now", L"Home", M::kPgHome},
                         {glyph::Calendar, L"Today", L"Calendar and tasks", M::kPgToday},
                         {glyph::Shelf, L"Shelf", L"Clipboard history, files, notes", M::kPgShelf},
                         {glyph::Tune, L"Controls", L"Devices", M::kPgControls},
                         {glyph::Power, L"System actions", L"Power and extra controls", M::kPgLaunch},
                         {glyph::Sparkle, L"Scenes", L"Profiles and automations", M::kPgScenes},
                         {glyph::Calendar, L"Calendar details", L"Accounts and events", Calendar},
                         {glyph::Settings, L"Settings", L"Look and behavior", Settings},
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
                         {glyph::Coffee, L"Float focus", L"Pin or unpin a focus session", PinFocus},
                         {glyph::System, L"Float performance", L"Pin or unpin CPU and memory", PinPerf},
                         {glyph::Schedule, L"Float clock", L"Pin or unpin time", PinClock},
                         {glyph::Watch,L"Float stopwatch",L"Pin or unpin elapsed time",PinWatch},
                         {glyph::Stop, L"End scene", L"Restore previous values", EndScene},
                         {glyph::ClearDay, L"Forecast", L"Weather", Weather},
                         {glyph::Keys, L"Keyboard language", L"Open Windows input language settings", KeyboardLanguage}};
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
        if (Row(p, 100 + indices[i], box, a.icon, a.name, active ? (a.cmd == Mic ? L"Muted" : L"On") : a.detail, active))
            Run(m, a.cmd);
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

static std::vector<Action> Matches(const S &raw, const M& m) {
    auto allowed=[&](int cmd){
        return (cmd!=M::kPgCapture || m.CaptureEnabled()) &&
               (cmd!=M::kPgGames || m.GameEnabled()) &&
               (!m.contextualIsland || (cmd!=Nav && cmd!=static_cast<int>(Tab)+static_cast<int>(M::kTabTodo))) &&
               (cmd!=Pause || m.timerOn) && (cmd!=EndScene || SceneActive());
    };
    std::vector<Action> found;
    auto q = Lower(Clean(raw));
    const bool browse = q == L"all commands";
    if (browse) q.clear();
    if (q.empty() && !browse) {
        // Useful defaults rather than a sixty-entry alphabetical dump.
        for(int i:{0,1,4,2,3,9})if(allowed(apps[i].cmd))found.push_back(apps[i]);
        return found;
    }
    if (q == L"wifi") q = L"wi-fi";
    if (q == L"meeting mode") q = L"meeting";
    auto find = [&](const auto &list) {
        for (auto a : list) {
            if (!allowed(a.cmd)) continue;
            if (Lower(S(a.name) + L" " + a.detail).find(q) != S::npos &&
                std::none_of(found.begin(), found.end(), [&](const auto& hit) { return hit.cmd == a.cmd; }))
                found.push_back(a);
        }
    };
    const bool show = PaletteQuery(q);
    for (int i = 0; i < PaletteCount; i++) {
        auto &v = palettes[i];
        if (show || (!q.empty() && Lower(S(L"Theme ") + v.name + L" " + v.detail).find(q) != S::npos))
            found.push_back({glyph::Sparkle, v.name, v.detail, FirstPalette + i});
    }
    if (show)
        return found;
    find(apps);
    find(devices);
    find(extras);
    return found;
}
static std::vector<int> FindCommandIds(const std::vector<Action>& list){
    std::vector<int> ids;ids.reserve(list.size());
    for(const auto& action:list)ids.push_back(action.cmd);
    return ids;
}
static bool SameFindQuery(const M& m){return m.coveFindSelection>=0&&m.coveFindQuery==m.fieldEdit&&m.coveFindVisit==m.pageVisit;}
static void FindUnavailable(M& m){
    m.coveFindUnavailable=true;
    m.coveMessage=L"Command is no longer available. Choose another result.";
}
void Submit(M &m) {
    auto req = Parse(m.fieldEdit);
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
        if (!m.shelf.AddText(req.text)) {
            m.coveMessage = L"Could not add this note";
            return;
        }
        m.shelfQuery.clear();
        m.covePage = M::kPgShelf;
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
        const int index=ResolveFindCommand(same?m.coveFindIds:std::vector<int>{},FindCommandIds(list),m.coveResult,same&&m.coveFindUnavailable);
        if(index<0){
            if(same&&(!m.coveFindIds.empty()||m.coveFindUnavailable))FindUnavailable(m);
            return;
        }
        const auto a=list[static_cast<size_t>(index)];
        Run(m, a.cmd);
        if (m.covePage < 0 && m.coveMessage.empty())
            m.coveMessage = S(a.name) + L"  ·  Done";
        return;
    }
    }
    m.field = M::kFieldNone;
    m.fieldEdit.clear();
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
        m.coveMessage.clear();
    }
    if(!SameFindQuery(m)){
        m.coveFindQuery=m.fieldEdit;m.coveFindVisit=m.pageVisit;
        m.coveFindSelection=0;m.coveFindScroll=0;m.coveFindIds.clear();m.coveFindUnavailable=false;
        p.ui.Snap(Ui::Id("cv.find.scroll"),0);
    }
    R field = Rect(r.left, r.top, Width(r), 46);
    c.Fill(field, 15, t.track);
    c.Stroke(field, 15, active ? t.accent : t.line, 1);
    c.Icon(glyph::Search, {r.left + 23, r.top + 23}, 21, t.textDim);
    c.Text(m.fieldEdit.empty() ? L"Find a tool, scene, theme or calculation" : m.fieldEdit + (active ? L"|" : L""),
           Rect(r.left + 45, r.top, Width(r) - 60, 46), Weight::Regular, 16, m.fieldEdit.empty() ? t.textDim : t.text);
    if (p.ui.Button(Ui::Id("cv.command"), field).clicked) {
        m.field = M::kFieldCommand;
        m.coveMessage.clear();
        p.wantFindFocus = true;
    }
    if (PaletteQuery(Lower(Clean(m.fieldEdit)))) {
        c.Text(narrow(r) ? L"Choose a theme" : L"Choose a theme     ·     ↑ ↓  Select       Enter  Apply",
               Rect(r.left + 8, r.top + 48, Width(r) - 16, 30), Weight::Regular, 12, t.textDim);
        PaletteGrid(p);
        return;
    }
    c.Text(m.coveMessage.empty() ? L"timer 15m    ·    volume 35    ·    focus 25    ·    task Buy tea" : m.coveMessage,
           Rect(r.left + 8, r.top + 48, Width(r) - 18, 30), Weight::Regular, 12, t.textDim);
    auto req = Parse(m.fieldEdit);
    if (req.kind == Kind::Value) {
        c.Text(req.text, Rect(r.left + 8, r.top + 88, Width(r) - 110, 65), Weight::Medium, 28, t.text);
        if (Chip(p, 621, Rect(r.right - 90, r.top + 104, 86, 34), L"Copy", true))
            Submit(m);
        return;
    }
    if (req.kind != Kind::Unrecognized) {
        S label = req.kind == Kind::Task ? L"Add task" : req.kind == Kind::Note ? (m.shelf.Keep() ? L"Save note to Shelf" : L"Add note until Cove closes") : req.text;
        S detail = req.kind == Kind::Timer || req.kind == Kind::Focus ? fmt::Clock(req.value)
                   : (req.kind == Kind::Task || req.kind == Kind::Note) ? req.text
                                                                      : L"";
        if (Row(p, 750, Rect(r.left, r.top + 85, Width(r), 60), glyph::Rocket, label, detail, req.kind != Kind::Invalid))
            Submit(m);
        return;
    }
    auto list=Matches(m.fieldEdit,m);
    auto currentIds=FindCommandIds(list);
    // Keyboard may have stepped the previous result index before this frame.
    // Resolve against the last displayed IDs before replacing that snapshot.
    if(!m.coveFindUnavailable&&!m.coveFindIds.empty()){
        const int mapped=ResolveFindCommand(m.coveFindIds,currentIds,m.coveResult);
        if(mapped<0){FindUnavailable(m);p.ui.Wake();}
        else m.coveResult=mapped;
    }
    m.coveFindIds=std::move(currentIds);
    int size=(int)list.size();
    if (!size) {
        const S query=Lower(Clean(m.fieldEdit));
        const bool translate=query==L"translate"||query==L"translation"||query==L"translator";
        c.Text(translate?L"Text translation is not available in Cove.":L"No matches", Rect(r.left + 8, r.top + 88, Width(r) - 16, 35), Weight::Regular, 14, t.text);
        if(translate)c.Text(L"Keyboard language changes your input language only.",Rect(r.left+8,r.top+122,Width(r)-16,24),Weight::Regular,11.5f,t.textDim);
        return;
    }
    const bool landing = Clean(m.fieldEdit).empty();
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
    const bool manualScroll=(p.ui.In().wheel!=0&&Inside(view,p.ui.In().mouse))||
        p.ui.IsActive(railId)||(p.ui.In().pressed&&Inside(rail,p.ui.In().pressPos));
    float off=sheet::Scroll(p.ui,"cv.find.scroll",m.coveFindScroll,view,layout.Content());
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
    const float step=(Width(view)-(layout.MaxScroll()>1.f?14.f:0.f))/cols;
    int chosen=-1;
    c.PushClip(view);
    for(int i=visible.first;i<visible.end;++i){
        const auto& a=list[i];
        R box=Rect(view.left+(i%cols)*step+2,view.top+(i/cols)*FindResultsLayout::rowH-off+2,step-5,FindResultsLayout::rowH-5);
        R hit{box.left,(std::max)(box.top,view.top),box.right,(std::min)(box.bottom,view.bottom)};
        if(Height(hit)<=0)continue;
        c.Fill(box,10,t.card);
        const bool selected=!m.coveFindUnavailable&&i==m.coveResult;
        c.Stroke(box,10,selected?t.accent.Alpha(.55f):t.hairTop.Alpha(.55f),1);
        if(Row(p,800+a.cmd,box,a.icon,a.name,a.detail,selected,&hit))chosen=i;
    }
    c.PopClip();
    sheet::Fades(p.ui,t,"cv.find.scroll",view,off,layout.Content());
    if(chosen>=0){m.coveResult=chosen;if(m.coveFindUnavailable)m.coveMessage.clear();m.coveFindUnavailable=false;Submit(m);return;}
    const float y=r.bottom-25;
    if(landing){
        if(Chip(p,990,Rect(r.left,y,115,25),L"All commands")){m.fieldEdit=L"all commands";m.coveResult=0;m.field=M::kFieldCommand;p.wantFindFocus=true;}
        if(Chip(p,991,Rect(r.left+121,y,88,25),L"Themes")){m.fieldEdit=L"themes";m.coveResult=0;m.field=M::kFieldCommand;p.wantFindFocus=true;}
    }else{
        c.Text(std::to_wstring(visible.first+1)+L"–"+std::to_wstring(visible.end)+L" of "+std::to_wstring(size),
               Rect(r.right-110,y,106,25),Weight::Regular,11.5f,t.textDim,Align::Right);
    }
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
    case M::kPgFind:
        Search(p);
        break;
    }
}
} // namespace cove
