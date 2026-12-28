// Cove scenes run on the UI thread. No extra workers, injected hooks or continuous process scans.
#include "pages.h"
#include "glyphs.h"
#include "cove.h"
#include "cove_logic.h"
#include <ctime>
#include <array>
#include <dwmapi.h>

namespace cove {
namespace {
using M = Model;
struct Recipe {
    const wchar_t *name;
    int glyph;
    int flags;
    int trigger;
    Trigger edge;
};
enum { Silent = 1, Screen = 2, Pomodoro = 4, PauseMedia = 8 };
Recipe recipes[] = {{L"Deep work", glyph::Timer, Silent | Pomodoro, 0, {}},
                    {L"Meeting", glyph::Meeting, Silent | Screen | PauseMedia, 0, {}},
                    {L"Cinema", glyph::Movie, Silent | Screen, 0, {}},
                    {L"Studio", glyph::Tune, Screen, 0, {}}};
constexpr int Count = (int)std::size(recipes);
struct Session {
    int active = -1;
    bool automatic = false;
    int trigger = 0;
    Change quiet, awake, focus;
    ULONGLONG ownedEnd = 0;
    int round = 0;
    bool rest = false;
} session;
int selected = 0;
bool initialized = false;
Text Key(int i) { return L"Cove.Scene." + std::to_wstring(i); }
void Load() {
    if (initialized)
        return;
    for (int i = 0; i < Count; i++) {
        auto &s = recipes[i];
        int bits = sys::ReadNum(Key(i).c_str(), s.flags);
        s.flags = bits & 15;
        s.trigger = std::clamp(bits >> 4, 0, 4);
    }
    initialized = true;
}
void Save() {
    auto &s = recipes[selected];
    sys::SaveNum(Key(selected).c_str(), s.flags | (s.trigger << 4));
}
struct Frame {
    HWND hwnd;
    DWORD pid;
    WINDOWPLACEMENT pos;
};
std::array<std::vector<Frame>, Count> layouts;
BOOL CALLBACK Inspect(HWND h, LPARAM l) {
    DWORD pid = 0;
    GetWindowThreadProcessId(h, &pid);
    if (!IsWindowVisible(h) || !pid || pid == GetCurrentProcessId() || GetWindow(h, GW_OWNER) || h == GetShellWindow() ||
        (GetWindowLongPtrW(h, GWL_EXSTYLE) & WS_EX_TOOLWINDOW) || !(GetWindowLongPtrW(h, GWL_STYLE) & WS_THICKFRAME))
        return TRUE;
    DWORD cloaked = 0;
    DwmGetWindowAttribute(h, DWMWA_CLOAKED, &cloaked, sizeof(cloaked));
    WINDOWPLACEMENT pos{};
    pos.length = sizeof(pos);
    if (!cloaked && !IsIconic(h) && GetWindowPlacement(h, &pos))
        reinterpret_cast<std::vector<Frame> *>(l)->push_back({h, pid, pos});
    return TRUE;
}
bool StillOurs(M &m) {
    return m.focusOn && m.focusEnd == session.ownedEnd && m.focusRound == session.round && m.focusBreak == session.rest;
}
} // namespace
void SnapLayout(Model &m, bool restore) {
    auto &positions = layouts[selected];
    if (!restore) {
        std::vector<Frame> items;
        EnumWindows(Inspect, reinterpret_cast<LPARAM>(&items));
        positions.swap(items);
        m.coveMessage = std::to_wstring(positions.size()) + L" windows saved in this session";
    } else {
        int ok = 0;
        for (const Frame &f : positions) {
            DWORD pid = 0;
            GetWindowThreadProcessId(f.hwnd, &pid);
            if (pid != f.pid || !IsWindowVisible(f.hwnd) || !MonitorFromRect(&f.pos.rcNormalPosition, MONITOR_DEFAULTTONULL))
                continue;
            auto pos = f.pos;
            pos.flags |= WPF_ASYNCWINDOWPLACEMENT;
            if (SetWindowPlacement(f.hwnd, &pos))
                ++ok;
        }
        m.coveMessage = std::to_wstring(ok) + L" windows requested";
    }
}
bool SceneActive(){return session.active!=-1;}
void Leave(Model &m) {
    if (session.active == -1)
        return;
    if (session.quiet.Restore(m.quiet != 0))
        m.SetQuiet(false);
    if (session.awake.Restore(m.awake))
        m.SetAwake(false);
    if (session.focus.applied && StillOurs(m))
        m.StopFocus();
    session = Session{};
    m.coveMessage = L"Scene ended";
}
void StartScene(Model &m, int id) {
    Load();
    if (id < 0 || id >= Count)
        return;
    Leave(m);
    selected = id;
    session.active = id;
    m.coveMessage.clear();
    auto flags = recipes[id].flags;
    if (session.quiet.Set((flags & Silent) != 0, m.quiet != 0))
        m.SetQuiet(true);
    if (session.awake.Set((flags & Screen) != 0, m.awake))
        m.SetAwake(true);
    if (session.focus.Set((flags & Pomodoro) != 0, m.focusOn)) {
        m.StartFocus(25, 5);
        session.ownedEnd = m.focusEnd;
        session.round = m.focusRound;
        session.rest = m.focusBreak;
    }
    if ((flags & PauseMedia) && m.hasTrack && m.track.playing)
        m.media.PauseOnly();
}
bool WatchGames() {
    Load();
    for (auto &recipe : recipes)
        if (recipe.trigger == 3)
            return true;
    return session.trigger == 3;
}
void Tick(Model &m) {
    Load();
    if (session.active >= 0) {
        if (!m.quiet)
            session.quiet.applied = false;
        if (!m.awake)
            session.awake.applied = false;
        if (session.focus.applied && !StillOurs(m)) {
            // A natural boundary is still owned by this scene. A separate restart or a user's time change is not.
            bool advanced = m.focusOn && m.focusBreak != session.rest && m.focusMin == 25 && m.breakMin == 5 &&
                            m.focusRound == session.round + (session.rest ? 1 : 0) && GetTickCount64() >= session.ownedEnd;
            if (advanced) {
                session.ownedEnd = m.focusEnd;
                session.round = m.focusRound;
                session.rest = m.focusBreak;
            } else
                session.focus.applied = false;
        }
    }
    std::array<bool, 5> condition{false, m.timerOn, m.recorder != nullptr, m.games.Playing(), false};
    bool needCall = session.trigger == 4;
    for (auto &r : recipes)
        needCall |= r.trigger == 4;
    if (needCall) {
        sys::cal::Event call;
        condition[4] = m.cals.Call(std::time(nullptr), call) && call.start <= std::time(nullptr);
    }
    if (session.automatic && !condition[session.trigger])
        Leave(m);
    for (int i = 0; i < Count; i++) {
        auto &r = recipes[i];
        if (r.edge.Edge(condition[r.trigger]) && session.active < 0) {
            StartScene(m, i);
            session.automatic = true;
            session.trigger = r.trigger;
        }
    }
}
void Scenes(PageCtx &p) {
    Load();
    auto &ui = p.ui;
    auto &t = p.shell;
    auto &c = ui.C();
    auto &m = p.m;
    auto r = p.area;
    bool tall = Width(r) < 620;
    float w = Width(r), left = tall ? w : std::floor(w * .30f);
    auto chip = [&](int id, float x, float y, float width, const Text &title, bool active = false) {
        return w::Chip(ui, t, Ui::Id("sc.button", id), Rect(x, y, width, 31), title, active);
    };
    float x = r.left, y = r.top;
    c.Text(L"Scenes", Rect(x + 6, y, left - 12, 30), Weight::Medium, 20, t.text);
    for (int i = 0; i < Count; i++) {
        auto &rec = recipes[i];
        auto line =
            Rect(x + (tall ? (i % 2) * left / 2 : 0), y + 39 + (tall ? i / 2 : i) * 45, tall ? left / 2 - 3 : left - 12, 40);
        auto h = ui.Button(Ui::Id("sc.pick", i), line);
        ui.Name(rec.name);
        ui.Mark(Ui::Role::Toggle, selected == i);
        if (h.clicked) {
            selected = i;
            m.sceneTriggerOpen=false;
            m.coveMessage.clear();
        }
        if (i == selected || h.hover)
            c.Fill(line, 12, t.accent.Alpha(i == selected ? .14f : .06f));
        c.Icon(rec.glyph, {line.left + 19, line.top + 20}, 19, i == selected ? t.accentHi : t.textDim);
        c.Text(rec.name, Rect(line.left + 38, line.top, Width(line) - 60, 40), Weight::Medium, 14, t.text);
        if (session.active == i)
            c.Dot({line.right - 13, line.top + 20}, 4, t.accentHi);
    }
    if (tall)
        y += 139;
    else
        x += left + 14;
    float right = r.right - 5, avail = right - x;
    Recipe &s = recipes[selected];
    c.Text(s.name, Rect(x, y, avail - 115, 31), Weight::Medium, 20, t.text);
    bool on = session.active == selected;
    if (chip(0, right - 112, y, 112, on ? L"End scene" : session.active >= 0 ? L"Switch scene" : L"Start scene", true)) {
        if (on)
            Leave(m);
        else
            StartScene(m, selected);
    }
    const wchar_t *names[] = {L"Quiet alerts", L"Keep awake", L"Focus 25 / 5", L"Pause music"};
    const wchar_t *triggers[] = {L"Manual", L"Timer", L"Recording", L"Game", L"Meeting"};
    c.Text(L"START WHEN",Rect(x,y+33,avail,16),Weight::Medium,10.5f,t.textDim);
    float widest=0;
    for(const auto* title:triggers)widest=(std::max)(widest,c.Measure(title,Weight::Medium,12));
    const float triggerW=(std::min)(avail,widest+29.f);
    const auto trigger=Rect(x,y+51,triggerW,31);
    const auto anchor=ui.Button(Ui::Id("sc.trigger"),trigger);
    ui.Name(L"Start when",triggers[s.trigger]);
    c.Fill(trigger,8,anchor.hover?t.cardHi:t.track);
    const float labelWidth=c.Measure(triggers[s.trigger],Weight::Medium,12);
    c.Text(triggers[s.trigger],Rect(trigger.left+8,trigger.top,labelWidth+2,31),Weight::Medium,12,t.text);
    // The chevron stays beside the label, not at the far edge of a wide button.
    c.Text(L"›",Rect(trigger.left+labelWidth+12,trigger.top,13,31),Weight::Medium,14,t.textDim,Align::Center);
    const bool open=m.sceneTriggerOpen;
    const auto revealId=Ui::Id("sc.trigger.reveal");
    const bool instant=m.InstantMotion();
    if(instant)ui.Snap(revealId,open?1.f:0.f);
    const float phase=instant?(open?1.f:0.f):ui.SmoothFrom(revealId,open?1.f:0.f,0.f,20.f);
    // Keep the anchor visible and interactive in every frame. Its adjacent
    // option pane never replaces it, including the release/closing frame.
    constexpr float menuGap=4.f,optionH=31.f;
    const float menuX=trigger.right+menuGap,menuAvail=(std::max)(1.f,right-menuX);
    const float optionW=(std::min)(menuAvail,widest+12.f);
    const int columns=std::clamp(static_cast<int>((menuAvail+menuGap)/(optionW+menuGap)),1,5);
    const int rows=(5+columns-1)/columns;
    const auto menu=Rect(menuX,trigger.top,columns*(optionW+menuGap)-menuGap,rows*(optionH+menuGap)-menuGap);
    const bool visible=open||phase>.005f,ready=open&&phase>=.95f;
    std::array<Ui::Hit,5> optionHits{};
    std::array<D2D1_RECT_F,5> optionBounds{};
    for(int i=0;i<5;++i){
        optionBounds[i]=Rect(menuX+(i%columns)*(optionW+menuGap),trigger.top+(i/columns)*(optionH+menuGap),optionW,optionH);
        if(ready){
            auto& hit=optionHits[i];
            hit=ui.Button(Ui::Id("sc.button",40+i),optionBounds[i]);
            ui.Name(triggers[i]);ui.Mark(Ui::Role::Toggle,s.trigger==i);
        }
    }
    if(anchor.clicked){
        m.sceneTriggerOpen=!open;
        ui.FocusOn(open?Ui::Id("sc.trigger"):Ui::Id("sc.button",40+s.trigger));
        ui.Wake();
    }else{
        for(int i=0;i<5;++i)if(optionHits[i].clicked){
            s.trigger=i;s.edge={};Save();
            m.sceneTriggerOpen=false;ui.FocusOn(Ui::Id("sc.trigger"));ui.Wake();
        }
        if(open&&ui.FreePress()&&!Inside(trigger,ui.In().mouse)&&!Inside(menu,ui.In().mouse)){
            m.sceneTriggerOpen=false;ui.FocusOn(Ui::Id("sc.trigger"));ui.Wake();
        }
    }
    const bool priorBlock=ui.Blocked();
    // At narrow widths the pane wraps into a second row. Paint it after the
    // underlying settings, and prevent their input until it is dismissed.
    if(visible&&rows>1)ui.Block(true);
    float gap = 8, bw = (avail - gap) / 2;
    for (int i = 0; i < 4; i++) {
        int flag = 1 << i;
        if (chip(2 + i, x + (i % 2) * (bw + gap), y + 87 + i / 2 * 34, bw, names[i], (s.flags & flag) != 0)) {
            s.flags ^= flag;
            Save();
        }
    }
    c.Text(s.trigger==1 && (s.flags&Pomodoro) ? L"Starting a timer also starts this scene and Focus." : on ? L"Changes apply on the next start." : L"Manual runs only when you start the scene.", Rect(x, y + 154, avail, 25),
           Weight::Regular, 12, t.textDim);
    const wchar_t *actions[] = {L"+ App", L"+ Folder", L"Open set", L"Clear set"};
    float foot = tall ? y + 224 : std::max(y + 217, r.bottom - 72);
    for (int i = 0; i < 4; ++i)
        if (chip(14 + i, x + i * avail / 4, y + 183, avail / 4 - 5, actions[i]))
            PostMessageW(m.notify, WorkspaceMessage, selected, i);

    c.Line({r.left, foot}, {r.right, foot}, t.line, 1);
    float q = tall ? 0 : std::floor(w * .48f);
    if (chip(6, r.left, foot + 11, 146, L"Save window layout"))
        SnapLayout(m, false);
    if (chip(7, r.left + 153, foot + 11, 146, L"Restore layout"))
        SnapLayout(m, true);
    c.Text(m.coveMessage.empty() ? L"Layouts last until quit. Apps and folders stay saved." : m.coveMessage,
           Rect(r.left + 5, foot + 45, tall ? w : q - 5, 25), Weight::Regular, 12, t.textDim);
    if (!tall)
        c.Text(L"Only one scene runs at a time.", Rect(r.left + q, foot + 11, w - q, 32), Weight::Regular, 13, t.textDim, Align::Right);
    ui.Block(priorBlock);
    if(visible&&phase>.005f){
        c.PushClip(Rect(menu.left,menu.top,Width(menu)*phase,Height(menu)));
        if(rows>1){Color back=t.bg.Mix(t.cardHi,.25f);back.a=1;c.Fill(menu,8,back);}
        for(int i=0;i<5;++i){
            const auto& box=optionBounds[i];
            const bool active=s.trigger==i;
            c.Fill(box,8,optionHits[i].hover?t.cardHi:t.track);
            if(active)c.Fill(box,8,t.accent.Alpha(.22f));
            c.Stroke(box,8,active?t.accent.Alpha(.55f):t.hairTop,1);
            c.Text(triggers[i],Inset(box,4,0),Weight::Medium,11.5f,active?t.text:t.textDim,Align::Center);
        }
        c.PopClip();
    }

}
// Native acceptance uses the actual Scenes renderer and hit list in an
// isolated verification process. No physical pointer or live profile needed.
bool VerifySceneSelector(Canvas& canvas, Model& m, const Theme& theme) {
    Load();
    const int originalMotion=m.reduceMotion, originalStyle=m.coveMotion;
    const bool originalOpen=m.sceneTriggerOpen;
    const Recipe original=recipes[selected];
    bool all=true;
    for(float width:{285.f,500.f,720.f}){
        for(bool instant:{true,false}){
            Ui trial;
            trial.Listen(true);
            m.reduceMotion=instant?1:0;
            m.coveMotion=0;
            m.sceneTriggerOpen=false;
            double now=0;
            const uint32_t collapsed=Ui::Id("sc.trigger");
            std::array<uint32_t,5> ids{};
            for(int i=0;i<5;++i)ids[i]=Ui::Id("sc.button",40+i);
            auto frame=[&](uint32_t fire=0,Input input=Input{}){
                if(fire)trial.Fire(fire);
                trial.Begin(canvas,input,.016f,now+=.016);
                PageCtx page{trial,m,theme,theme,nullptr,nullptr,0,Rect(0,0,width,520)};
                Scenes(page);
                trial.End();
            };
            D2D1_RECT_F anchorBounds{};
            bool anchored=false;
            auto stable=[&](){
                const auto& items=trial.Items();
                const auto at=std::find_if(items.begin(),items.end(),[&](const auto& item){return item.id==collapsed;});
                if(at==items.end())return false;
                if(!anchored){anchorBounds=at->r;anchored=true;}
                return at->r.left==anchorBounds.left&&at->r.right==anchorBounds.right&&at->r.top==anchorBounds.top&&at->r.bottom==anchorBounds.bottom;
            };
            auto matches=[&](bool closed,int expected)->bool{
                int single=0,choices=0,checked=0,last=-1;
                std::vector<D2D1_RECT_F> bounds;
                for(const auto& item:trial.Items()){
                    if(item.id==collapsed){++single;continue;}
                    auto found=std::find(ids.begin(),ids.end(),item.id);
                    if(found==ids.end())continue;
                    const int at=static_cast<int>(found-ids.begin());
                    if(at<=last||item.r.left<anchorBounds.right||item.r.right>width||item.r.right<=item.r.left||item.role!=Ui::Role::Toggle)return false;
                    for(const auto& old:bounds)
                        if(item.r.left<old.right&&item.r.right>old.left&&item.r.top<old.bottom&&item.r.bottom>old.top)return false;
                    bounds.push_back(item.r);last=at;++choices;
                    if(item.on){++checked;if(expected>=0&&at!=expected)return false;}
                }
                return stable()&&single==1&&(closed?choices==0:choices==5&&checked==1);
            };
            auto settle=[&](){
                for(int n=0;n<(instant?1:24);++n){frame();all&=stable();}
            };
            frame();all&=stable()&&matches(true,-1);
            for(int i=0;i<5;++i){
                frame(collapsed);all&=matches(true,-1)&&m.sceneTriggerOpen;
                settle();all&=matches(false,recipes[selected].trigger);
                frame(ids[i]);all&=stable()&&!m.sceneTriggerOpen&&recipes[selected].trigger==i;
                settle();all&=matches(true,-1)&&trial.Focused()==collapsed;
            }
            // A click away closes the menu without changing its trigger.
            frame(collapsed);settle();
            Input outside{};
            outside.mouse=outside.pressPos={-50,-50};outside.pressed=outside.down=true;
            frame(0,outside);all&=!m.sceneTriggerOpen&&recipes[selected].trigger==4;
            settle();all&=matches(true,-1);
        }
    }
    recipes[selected]=original;
    Save();
    m.reduceMotion=originalMotion;m.coveMotion=originalStyle;m.sceneTriggerOpen=originalOpen;
    return all;
}
} // namespace cove
