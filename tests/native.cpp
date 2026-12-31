#include <winrt/base.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Devices.Radios.h>
#include <thread>
#include "verification.h"
#include "feeds.h"
#include "faces.h"
#include "screen_time_file.h"
#include "completion_fx.h"
#include "pages.h"
#include "text_entry.h"
#include "page_sheet.h"
#include "device_sheet_layout.h"
#include "cove_landscape.h"
#include "shelf_ui.h"
#include "settings_search.h"
#include "app_icons.h"
#include "drawer.h"
#include "find_shortcut.h"
#include "find_icons.h"
#include "drawer_corner_policy.h"
#include "interaction_motion.h"
#include "deskpill.h"
#include "stage.h"
#include "stageprefs.h"
#include "glyphs.h"
#include "cove_logic.h"
#include "pin_media_controls.h"
#include "pin_placement.h"
#include "cove.h"
#include <cstdio>
#include <chrono>
#include <algorithm>
#include <shobjidl.h>
#include <psapi.h>
#include <shlobj.h>
#include <map>
#include <set>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iterator>
// No real calendar accounts, scene presets, clipboard or saved preferences in this test binary.
namespace sys {
std::map<std::wstring, int> nums;
std::map<std::wstring, std::wstring> texts;
bool failShortcutSave=false;
unsigned shortcutSaveAttempts=0;
void SaveText(const wchar_t *k, const std::wstring &s) { texts[k] = s; }
bool TrySaveText(const wchar_t *k, const std::wstring &s) {
    if(wcscmp(k,L"CoveLaunchLinks")==0)++shortcutSaveAttempts;
    if(failShortcutSave&&wcscmp(k,L"CoveLaunchLinks")==0)return false;
    texts[k]=s;return true;
}
std::wstring ReadText(const wchar_t *k) { return texts[k]; }
void SaveNum(const wchar_t *k, int n) { nums[k] = n; }
int ReadNum(const wchar_t *k, int n) { return nums.count(k) ? nums.at(k) : n; }
bool ReadFlag(const wchar_t *k, bool b) { return ReadNum(k, b) != 0; }
void SaveFlag(const wchar_t *k, bool b) { SaveNum(k, b); }
bool HasPrefs() { return false; }
std::wstring ClipText() { return {}; }
} // namespace sys
#define CHECK(x)                                                                                                                 \
    do {                                                                                                                         \
        if (!(x)) {                                                                                                              \
            printf("Failed at line %d: %s\n", __LINE__, #x);                                                                     \
            return 1;                                                                                                            \
        }                                                                                                                        \
    } while (false)
#define HR(x) CHECK(SUCCEEDED(x))
using M = Model;
namespace cove {
void StartScene(M &, int);
}
int SaveBitmap(IWICBitmap* bmp, UINT w, UINT h, const std::wstring& path) {
    ComPtr<IWICStream> stream;
    HR(gfx::Wic()->CreateStream(&stream));
    HR(stream->InitializeFromFilename(path.c_str(), GENERIC_WRITE));
    ComPtr<IWICBitmapEncoder> enc;
    HR(gfx::Wic()->CreateEncoder(GUID_ContainerFormatPng, nullptr, &enc));
    HR(enc->Initialize(stream.Get(), WICBitmapEncoderNoCache));
    ComPtr<IWICBitmapFrameEncode> frame;
    HR(enc->CreateNewFrame(&frame, nullptr));
    HR(frame->Initialize(nullptr));
    HR(frame->SetSize(w, h));
    auto fmt = GUID_WICPixelFormat32bppBGRA;
    HR(frame->SetPixelFormat(&fmt));
    HR(frame->WriteSource(bmp, nullptr));
    HR(frame->Commit());
    HR(enc->Commit());
    return 0;
}

// Observe completed Frame calls that submitted a frame. Intervals include
// waitable-object pacing and the fixture's dispatch latency, not scan-out.
struct MotionTrace {
    using Clock=std::chrono::steady_clock;
    Clock::time_point previous{};
    double depth=0;
    bool started=false;
    std::vector<double> intervals, submits, steps;
    void Begin(double initial) { depth=initial;started=false; }
    void Presented(double current,double submitMs) {
        const auto now=Clock::now();
        if(started)intervals.push_back(std::chrono::duration<double,std::milli>(now-previous).count());
        previous=now;started=true;
        submits.push_back(submitMs);
        steps.push_back(std::abs(current-depth));
        depth=current;
    }
    bool Report(const char* phase,const char* unit,bool first=false) {
        if(intervals.empty() || submits.empty() || steps.empty())return false;
        std::ofstream out("build/motion.csv",first?std::ios::trunc:std::ios::app);
        if(first)out<<"phase,metric,count,p50,p95,p99,max\n";
        auto emit=[&](const char* metric,std::vector<double>& samples){
            std::sort(samples.begin(),samples.end());
            auto percentile=[&](size_t p){return samples[(samples.size()*p+99)/100-1];};
            out<<phase<<','<<metric<<','<<samples.size()<<','<<percentile(50)<<','<<percentile(95)
               <<','<<percentile(99)<<','<<samples.back()<<'\n';
            printf("Motion %s %s n=%zu p50=%.3f p95=%.3f p99=%.3f max=%.3f\n",
                   phase,metric,samples.size(),percentile(50),percentile(95),percentile(99),samples.back());
        };
        emit("frame_interval_ms",intervals);
        emit("submission_ms",submits);
        emit(unit,steps);
        out.close();
        return out.good() && steps.back()>0;
    }
};

struct IslandChecks {
    static void OpenOrdinary(DeskPill& d){d.OpenPrimary();}
    // Derive the crossing from the actual floating target, not the cached
    // drawer context or an assumed 20-DIP position. The horizontal overlap
    // is still required: a wholly misaligned reveal strip is a real failure.
    static bool FloatingGap(DeskPill& d,const RECT& strip,POINT& gap,POINT& away){
        const auto goal=d.Goal();
        const auto box=d.Box(goal,0);
        if(d.spec.edge!=0||goal.flat>=.5f||d.scale<=0.f||box.top<=0.f||
           box.right<=box.left||box.bottom<=box.top)return false;
        const LONG bodyLeft=d.monitor.left+static_cast<LONG>(std::ceil(box.left*d.scale));
        const LONG bodyRight=d.monitor.left+static_cast<LONG>(std::ceil(box.right*d.scale));
        const LONG bodyTop=d.monitor.top+static_cast<LONG>(std::floor(box.top*d.scale));
        const LONG lo=(std::max)(strip.left,bodyLeft),hi=(std::min)(strip.right,bodyRight);
        printf("Floating reveal geometry: strip span=%ld, body span=%ld, overlap=%ld, air gap=%ld, dpi=%.2f\n",
            strip.right-strip.left,bodyRight-bodyLeft,hi-lo,bodyTop-d.monitor.top,d.scale);
        if(hi<=lo||bodyTop<=d.monitor.top+1)return false;
        gap={lo+(hi-lo)/2,d.monitor.top+(bodyTop-d.monitor.top)/2};
        away={gap.x,d.monitor.bottom-4};
        const auto inCorridor=[&](POINT pt){
            return cove::FloatingIslandApproach(d.spec.edge,(pt.x-d.monitor.left)/d.scale,
                (pt.y-d.monitor.top)/d.scale,d.MW,d.MH,box.left,box.top,box.right,box.bottom);
        };
        return gap.y<bodyTop&&inCorridor(gap)&&!inCorridor(away);
    }
    static int Window(M& m) {
        DeskPill d(m);
        CHECK(d.Create());
        auto monitor = MonitorFromPoint({0,0}, MONITOR_DEFAULTTOPRIMARY);
        d.onEdit = [&] { d.Edit(monitor, M::kEditFromDesk); };
        std::function<void()> frameCheck;
        auto pump = [&](int ms) {
            auto end = GetTickCount64() + ms;
            while (GetTickCount64() < end) {
                MSG msg;
                while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
                    TranslateMessage(&msg);
                    DispatchMessageW(&msg);
                }
                if (d.Needs() && d.Ready()) {d.Frame(Theme::From(Seed{}));if(frameCheck)frameCheck();}
                else Sleep(2);
            }
        };
        auto point = [&](float x, float y) {
            return MAKELPARAM((int)std::lround((x - d.windowView.x) * d.scale), (int)std::lround((y - d.windowView.y) * d.scale));
        };
        d.Want(true, monitor);
        pump(900);
        CHECK(IsWindowVisible(d.Window()) && d.drawnOnce);
        RECT stableIslandWindow{};CHECK(GetWindowRect(d.hwnd,&stableIslandWindow));
        const auto compactSurface=[&]{
            return d.ctx&&d.bufW>0&&d.bufH>0&&
                static_cast<uint64_t>(d.bufW)*d.bufH <
                static_cast<uint64_t>(stableIslandWindow.right-stableIslandWindow.left)*
                static_cast<uint64_t>(stableIslandWindow.bottom-stableIslandWindow.top);
        };
        const auto regionContainsBody=[&]{
            HRGN region=CreateRectRgn(0,0,0,0);
            const auto& pose=d.drawnPose;
            const float cx=pose.ax+(pose.angle==-90.f?pose.thick/2:pose.angle==90.f?-pose.thick/2:0.f);
            const float cy=pose.ay+(pose.angle==0.f?pose.thick/2:0.f);
            const LPARAM pt=point(cx,cy);
            const bool included=region&&GetWindowRgn(d.hwnd,region)!=ERROR&&
                PtInRegion(region,(short)LOWORD(pt),(short)HIWORD(pt));
            if(region)DeleteObject(region);
            return included;
        };
        const auto stablePresented=[&]{
            RECT current{};
            return IsWindowVisible(d.hwnd)&&GetWindowRect(d.hwnd,&current)&&EqualRect(&current,&stableIslandWindow)&&
                d.ctx&&(d.hostGlass||d.visual)&&!d.swapPending&&regionContainsBody();
        };
        CHECK(compactSurface()&&stablePresented());
        // A clipped full-monitor HWND is not a full-monitor input surface.
        POINT outside{stableIslandWindow.right-10,stableIslandWindow.bottom-10};
        CHECK(WindowFromPoint(outside)!=d.hwnd);
        CHECK(!d.HitNative(outside.x-stableIslandWindow.left,outside.y-stableIslandWindow.top));
        {
            const int priorReduce=m.reduceMotion, priorMode=m.coveMotion;
            m.reduceMotion=0;m.coveMotion=0;
            MotionTrace hide;
            verification::perf=true;
            for(int pass=0;pass<4;++pass){
                CHECK(d.appear.value>90);
                hide.Begin(d.appear.value);
                auto observed=verification::pillFrames;
                frameCheck=[&]{
                    if(observed!=verification::pillFrames){
                        observed=verification::pillFrames;
                        hide.Presented(d.appear.value,verification::pillSubmitMs);
                    }
                };
                d.Want(false,monitor);
                for(int n=0;n<100 && (IsWindowVisible(d.Window()) || d.Needs());++n)pump(30);
                frameCheck={};
                CHECK(!IsWindowVisible(d.Window()) && !d.Needs());
                d.Want(true,monitor);
                for(int n=0;n<100 && d.appear.value<100;++n)pump(30);
                CHECK(IsWindowVisible(d.Window()) && d.appear.value>=99);
            }
            verification::perf=false;
            m.reduceMotion=priorReduce;m.coveMotion=priorMode;
            CHECK(hide.Report("island_hide","step_percent_points",true));
        }
        // Alt-hover must immediately give back every covered pixel; only the
        // return may animate without a second click-through window.
        {
            const int oldReduce=m.reduceMotion,oldMotion=m.coveMotion,oldContrast=m.a11yContrast;
            m.reduceMotion=0;m.coveMotion=0;m.a11yContrast=M::kContrastOff;
            auto emptyRegion=[&]{
                RECT region{};
                return GetWindowRgnBox(d.hwnd,&region)==NULLREGION;
            };
            const LPARAM center=point(d.drawnPose.ax,d.drawnPose.ay+d.drawnPose.thick/2);
            POINT covered{static_cast<short>(LOWORD(center)),static_cast<short>(HIWORD(center))};
            CHECK(d.HitNative(covered.x,covered.y)&&ClientToScreen(d.hwnd,&covered));
            d.Aside(true);
            CHECK(d.aside&&emptyRegion()&&WindowFromPoint(covered)!=d.hwnd);
            d.Aside(false,true);
            CHECK(!d.aside&&emptyRegion()&&d.appear.value==0.f&&d.appear.target>90.f);
            bool intermediate=false;
            frameCheck=[&]{if(d.appear.value>0.5f&&d.appear.value<99.f)intermediate=true;};
            pump(800);frameCheck={};
            CHECK(intermediate&&d.appear.value>=99.f&&!emptyRegion());
            // Reversal and capture/away bypass: the region is empty immediately,
            // no animation during explicit privacy paths, modes preserve scope.
            d.Aside(true);d.Aside(false,true);pump(24);d.Aside(true);
            CHECK(emptyRegion()&&WindowFromPoint(covered)!=d.hwnd);
            m.reduceMotion=1;d.Aside(false,true);CHECK(emptyRegion());pump(200);
            CHECK(d.appear.value>=99.f&&!emptyRegion());
            const float settled=d.appear.value;
            d.Aside(true);CHECK(emptyRegion());d.Aside(false);CHECK(d.appear.value==settled);pump(120);
            m.reduceMotion=oldReduce;m.coveMotion=oldMotion;m.a11yContrast=oldContrast;
            puts("Alt-hover compact dodge releases pixels immediately, returns through presented motion, preserves capture/instant paths");
        }
        m.StartTimer(91);
        // Neither a passing cursor nor a deliberate dwell can create another pill.
        d.hot = false;
        d.model.peekDelay = 550;
        auto entry = point(d.drawnPose.ax, d.drawnPose.ay + 12);
        SendMessageW(d.hwnd, WM_MOUSEMOVE, 0, entry);
        pump(150);
        CHECK(!d.peekRoom);
        SendMessageW(d.hwnd, WM_MOUSELEAVE, 0, 0);
        pump(500);
        CHECK(!d.peekRoom);
        d.hot = true;
        SendMessageW(d.hwnd, WM_TIMER, DeskPill::kPeekDelay, 0);
        pump(600);
        CHECK(!d.peekRoom && d.peek.value == 0 && d.drawnPose.len == d.Goal().len && d.drawnPose.thick == d.Goal().thick);
        struct IslandCursorRestore { POINT where{}; IslandCursorRestore(){GetCursorPos(&where);} ~IslandCursorRestore(){SetCursorPos(where.x,where.y);} } cursorRestore;
        auto click = [&](float x, float y) {
            LPARAM pt = point(x, y);
            POINT screenPoint{static_cast<short>(LOWORD(pt)), static_cast<short>(HIWORD(pt))};
            ClientToScreen(d.hwnd, &screenPoint);
            // WM_MOUSEMOVE generated by real capture must agree with our test click.
            SetCursorPos(screenPoint.x, screenPoint.y);
            pump(40);
            SendMessageW(d.hwnd, WM_LBUTTONDOWN, MK_LBUTTON, pt);
            pump(48);
            for(int i=0;d.input.pressed&&i<10;++i)pump(40);
            SendMessageW(d.hwnd, WM_LBUTTONUP, 0, pt);
            pump(100);
            for(int i=0;d.input.released&&i<10;++i)pump(40);
        };
        float x = d.drawnPose.ax, y = d.drawnPose.ay + d.drawnPose.thick/2;
        int opened=0;
        d.onOpen=[&]{++opened;};
        // An interrupted press cannot open a tray or alter an activity.
        LPARAM pt=point(x,y);
        SendMessageW(d.hwnd, WM_LBUTTONDOWN, MK_LBUTTON, pt);
        pump(48);
        CHECK(d.input.down && d.quickDown==0);
        SendMessageW(d.hwnd, WM_CANCELMODE, 0, 0);
        CHECK(!d.input.down && d.quickDown==0 && GetCapture()!=d.hwnd);
        SendMessageW(d.hwnd, WM_LBUTTONUP, 0, pt);
        pump(100);
        CHECK(opened==0 && !m.timerPaused);
        m.StartFocus(25,5);
        const auto prior=d.drawnPose;
        d.Watch();pump(180);
        CHECK(d.drawnPose.len==prior.len && d.drawnPose.thick==prior.thick);
        const int initialBefore=m.initialTab,pendingBefore=m.covePage;
        m.initialTab=2;m.covePage=-1;
        click(x,y);
        CHECK(opened==1 && m.covePage==-1 && m.OpenPage()==M::kPgShelf && !m.timerPaused && m.focusOn);
        m.initialTab=initialBefore;m.covePage=pendingBefore;
        m.StopFocus();
        // Legacy quick operations remain available in the explicit classic layout.
        d.QuickAction(1);CHECK(m.timerPaused);
        d.QuickAction(2);CHECK(m.TimerSeconds()==151);
        m.covePage = -1;
        m.StopTimer();
        d.ShowQuick(false);
        pump(550);
        CHECK(!d.peekRoom);
        auto pref = sys::nums;
        const auto savedAnchor=d.Goal().ax;
        SendMessageW(d.hwnd, WM_RBUTTONUP, 0, 0);
        CHECK(!d.Editing()); // a stray release outside the island cannot edit
        auto rightPoint=point(d.drawnPose.ax,d.drawnPose.ay+d.drawnPose.thick/2);
        bool entryContinuous=true,entryFade=false,firstSnapshot=false;
        int entryReadyCalls=0;
        d.entryPixelCheck=true;
        const auto visibleBeforeEntry=d.drawnPose;
        d.onEditReady=[&]{++entryReadyCalls;entryContinuous=entryContinuous&&d.EditorOwnsScreen()&&stablePresented()&&d.intro==0.f;};
        const auto entryContext=d.ctx.Get();const auto entryPresenter=d.hostGlass;const auto entryVisual=d.visual.Get();
        frameCheck=[&]{
            if(d.editing){
                entryContinuous=entryContinuous&&stablePresented()&&d.ctx.Get()==entryContext&&d.hostGlass==entryPresenter&&d.visual.Get()==entryVisual;
                if(d.entrySubmitted){
                    firstSnapshot=true;
                    entryContinuous=entryContinuous&&!d.EditorOwnsScreen()&&d.intro==0.f&&d.entryPixelAlpha>=200&&
                        std::fabs(d.drawnPose.len-visibleBeforeEntry.len)<.1f&&std::fabs(d.drawnPose.ax-visibleBeforeEntry.ax)<.1f;
                }
                entryFade=entryFade||(d.intro>.001f&&d.intro<.99f);
            }
        };
        SendMessageW(d.hwnd,WM_RBUTTONDOWN,MK_RBUTTON,rightPoint);
        SendMessageW(d.hwnd,WM_RBUTTONUP,0,rightPoint);
        // Opening retains the last valid visible island, not a blank HWND.
        CHECK(!d.revealAfterFrame && IsWindowVisible(d.Window()));
        pump(450);
        frameCheck={};
        CHECK(entryContinuous&&firstSnapshot&&entryReadyCalls==1&&(m.InstantMotion()||m.HighContrast()||entryFade));
        d.entryPixelCheck=false;d.onEditReady={};
        CHECK(d.editing && d.tray == 2 && IsWindowVisible(d.Window()) && !d.revealAfterFrame);
        CHECK(std::fabs(d.pose.ax-savedAnchor)<.1f);
        auto* editorTarget=d.ctx.Get();auto* editorPresenter=d.hostGlass;auto* editorSwap=d.swap.Get();
        const auto savedDeskFill=d.spec.fill,savedAppFill=d.spec.fillApps;
        for(int material:{DeskPill::kFillTheme,DeskPill::kFillAccent,DeskPill::kFillGlass,DeskPill::kFillClear,DeskPill::kFillGradient,DeskPill::kFillGlass}){
            d.spec.fill=material;d.Poke();pump(90);
            CHECK(IsWindowVisible(d.Window())&&d.ctx.Get()==editorTarget&&d.hostGlass==editorPresenter&&d.swap.Get()==editorSwap);
            d.SetPreview(true);d.spec.fillApps=material;d.Poke();pump(90);
            CHECK(IsWindowVisible(d.Window())&&d.ctx.Get()==editorTarget&&d.hostGlass==editorPresenter&&d.swap.Get()==editorSwap);
            d.SetPreview(false);pump(90);
            CHECK(IsWindowVisible(d.Window())&&d.ctx.Get()==editorTarget&&d.hostGlass==editorPresenter&&d.swap.Get()==editorSwap);
        }
        d.spec.fill=savedDeskFill;d.spec.fillApps=savedAppFill;d.Poke();pump(100);
        SendMessageW(d.hwnd, WM_KEYDOWN, VK_RIGHT, 0);
        pump(120);
        CHECK(d.Sh().len > 360 && m.islandWidth == 360);
        // Choose a real editor tile then cancel. Nothing may leak into live preferences.
        auto hitId=[&](unsigned id){
            auto it=std::find_if(d.ui.Items().begin(),d.ui.Items().end(),[&](const auto& item){return item.id==id;});
            if(it==d.ui.Items().end())return false;
            auto r=it->r;click((r.left+r.right)/2,(r.top+r.bottom)/2);return true;
        };
        const auto styleBounds=d.BarRect();
        bool sectionContinuous=true,sectionMoved=false;
        frameCheck=[&]{
            const auto next=d.BarRect();
            sectionContinuous=sectionContinuous&&std::fabs(Width(next)-Width(styleBounds))<.1f&&
                std::fabs(Height(next)-Height(styleBounds))<.1f&&d.sectionAlpha>=.419f&&stablePresented();
            sectionMoved=sectionMoved||d.sectionAlpha<.99f;
        };
        CHECK(hitId(Ui::Id("dk.context.widgets")) && d.tray==1);
        pump(100);frameCheck={};
        CHECK(sectionContinuous&&(m.InstantMotion()||sectionMoved)&&Height(d.BarRect())<=280.f);
        CHECK(d.Ctx()==0 && M::IslandMask(d.spec.items)==3 && m.islandWidgetMask==3);
        CHECK(hitId(Ui::Id("dk.idle.widget",0)));
        printf("Editor desktop toggle: draft mask %d, saved mask %d, context %d, editing %d\n", M::IslandMask(d.spec.items), m.islandWidgetMask, d.Ctx(), (int)d.Editing());
        CHECK(M::IslandMask(d.spec.items)==2 && m.islandWidgetMask==3);
        CHECK(hitId(Ui::Id("dk.full.catalog")) && d.tray==3);
        CHECK(d.spec.split);
        CHECK(M::IslandMask(d.spec.items)==2 && d.previewIdle);
        // Dormant selected widgets retain recognizable positions in the placement view.
        d.spec.items={M::kDDate,M::kDClock,M::kWWeather,M::kDMusic,M::kDLyrics,M::kDCover,M::kDBars,M::kDTasks};
        d.Sh().len=650;d.Poke();pump(350);
        CHECK(Width(d.BarRect())<=620.f && Height(d.BarRect())<=306.f);
        CHECK(std::fabs(Width(d.BarRect())-Width(styleBounds))<.1f&&std::fabs(Height(d.BarRect())-Height(styleBounds))<.1f);
        auto cat=std::find_if(d.ui.Items().begin(),d.ui.Items().end(),[](const auto& item){return item.id==Ui::Id("dk.chip",M::kDClock);});
        CHECK(cat!=d.ui.Items().end()&&std::fabs(Height(cat->r)-38.f)<.1f);
        // Actual catalog rail: no page arrows; whole rows, safe pointer drag,
        // keyboard stepping and reveal across the former pagination boundary.
        const auto offered=d.Offered();
        const int catalogCols=Width(d.BarRect())>=600?4:Width(d.BarRect())>=430?3:2;
        const int catalogMax=(static_cast<int>(offered.size())+catalogCols-1)/catalogCols-3;
        const auto railId=Ui::Id("dk.catalog.scroll")^0x7b8b1d31u;
        auto hasCatalogHit=[&](uint32_t id){return std::any_of(d.ui.Items().begin(),d.ui.Items().end(),[&](const auto& item){return item.id==id;});};
        CHECK(catalogMax>0 && !hasCatalogHit(Ui::Id("dk.prev")) && !hasCatalogHit(Ui::Id("dk.next")));
        const auto railHit=std::find_if(d.ui.Items().begin(),d.ui.Items().end(),[&](const auto& item){return item.id==railId;});
        CHECK(railHit!=d.ui.Items().end()&&railHit->role==Ui::Role::Slider);
        const auto rail=railHit->r;
        const auto beforeScrollItems=d.spec.items;
        auto railMove=[&](float yAt){
            LPARAM local=point((rail.left+rail.right)/2,yAt);
            POINT screenPoint{static_cast<short>(LOWORD(local)),static_cast<short>(HIWORD(local))};
            ClientToScreen(d.hwnd,&screenPoint);SetCursorPos(screenPoint.x,screenPoint.y);
            SendMessageW(d.hwnd,WM_MOUSEMOVE,MK_LBUTTON,local);pump(80);return local;
        };
        auto railTop=railMove(rail.top+1.f);
        SendMessageW(d.hwnd,WM_LBUTTONDOWN,MK_LBUTTON,railTop);pump(80);
        auto railBottom=railMove(rail.bottom-1.f);
        SendMessageW(d.hwnd,WM_LBUTTONUP,0,railBottom);pump(100);
        CHECK(d.widgetRow==catalogMax && hasCatalogHit(Ui::Id("dk.chip",offered.back())));
        CHECK(!hasCatalogHit(Ui::Id("dk.chip",offered.front())) && d.spec.items==beforeScrollItems && d.drag==DeskPill::Drag::None);
        d.ui.FocusOn(railId);d.EditKey(VK_UP);pump(100);
        CHECK(d.widgetRow==catalogMax-1);
        click((rail.left+rail.right)/2,rail.top+1.f);
        CHECK(d.widgetRow==0 && hasCatalogHit(Ui::Id("dk.chip",offered.front())));
        SendMessageW(d.hwnd,WM_MOUSEWHEEL,MAKEWPARAM(0,static_cast<WORD>(-WHEEL_DELTA)),0);pump(100);
        CHECK(d.widgetRow==1 && d.spec.items==beforeScrollItems);
        click((rail.left+rail.right)/2,rail.top+1.f);
        CHECK(d.widgetRow==0);
        d.ui.FocusOn(Ui::Id("dk.chip",offered[3*catalogCols-1]));
        d.EditKey(VK_TAB);pump(100);
        CHECK(d.widgetRow==1 && d.ui.Focused()==Ui::Id("dk.chip",offered[3*catalogCols]) && hasCatalogHit(d.ui.Focused()));
        click((rail.left+rail.right)/2,rail.top+1.f);
        CHECK(d.widgetRow==0 && d.spec.items==beforeScrollItems);
        puts("Island widget catalog pointer rail, keyboard reveal, whole-row scrolling and selection stability passed");
        CHECK(d.placed.size()==d.spec.items.size());
        auto task=std::find_if(d.placed.begin(),d.placed.end(),[](const auto& slot){return slot.kind==M::kDTasks;});
        CHECK(task!=d.placed.end()&&task->idle);
        d.input.pressPos={d.pose.ax+task->x+task->w/2,d.pose.ay+d.pose.thick/2};
        d.PressPill();CHECK(d.drag==DeskPill::Drag::Item);
        d.input.mouse={d.pose.ax-d.pose.len/3,d.pose.ay+d.pose.thick/2};
        d.DragNow();d.Land();
        CHECK(std::find(d.spec.items.begin(),d.spec.items.end(),M::kDTasks)<std::find(d.spec.items.begin(),d.spec.items.end(),M::kDClock));
        d.ui.FocusOn(Ui::Id("dk.chip",M::kDTasks));
        CHECK(d.MoveWidgetSelection(VK_DOWN));
        CHECK(std::find(d.spec.items.begin(),d.spec.items.end(),M::kDTasks)>std::find(d.spec.items.begin(),d.spec.items.end(),M::kDClock));
        CHECK(d.MoveWidgetSelection(VK_UP));
        d.ui.FocusOn(Ui::Id("dk.chip",M::kDClock));
        const auto savedOrder=d.spec.items;
        CHECK(!d.MoveWidgetSelection(VK_DOWN)&&d.spec.items==savedOrder);
        puts("Editor keyboard lane move and fixed-role protection passed");
        // Cancel must still restore both original contexts.
        d.spec.deskPinned=false;d.spec.appPinned=true;CHECK(m.pillDesk==1&&!m.contextPin);
        SendMessageW(d.hwnd, WM_KEYDOWN, VK_ESCAPE, 0);
        pump(850);
        CHECK(!d.Editing() && m.islandWidth == 360 && m.islandWidgetMask==3 && sys::nums == pref && m.pillDesk && !m.contextPin);
        rightPoint=point(d.drawnPose.ax,d.drawnPose.ay+d.drawnPose.thick/2);
        SendMessageW(d.hwnd,WM_RBUTTONDOWN,MK_RBUTTON,rightPoint);
        SendMessageW(d.hwnd,WM_RBUTTONUP,0,rightPoint);
        pump(350);
        auto bar = d.BarRect();
        CHECK(d.tray == 2);
        SendMessageW(d.hwnd, WM_KEYDOWN, VK_RIGHT, 0);
        pump(120);
        CHECK(hitId(Ui::Id("dk.context.widgets")) && d.tray==1);
        CHECK(hitId(Ui::Id("dk.idle.widget",0)) && hitId(Ui::Id("dk.idle.widget",4)));
        CHECK(M::IslandMask(d.spec.items)==18 && m.islandWidgetMask==3);
        bar = d.BarRect();
        // Done must present at least one intermediate, noninteractive control
        // fade frame and land on the separately saved live profile.
        const int priorEditorMotion=m.coveMotion,priorEditorReduce=m.reduceMotion;
        m.coveMotion=0;m.reduceMotion=0;
        bool fadingEditor=false,editorHitsDuringFade=false,exitContinuous=true;
        int doneCalls=0;
        auto* beforeExitContext=d.ctx.Get();auto* beforeExitPresenter=d.hostGlass;auto* beforeExitVisual=d.visual.Get();
        d.onDone=[&]{++doneCalls;exitContinuous=exitContinuous&&stablePresented()&&compactSurface()&&!d.Editing()&&!d.doneAfterPresent;};
        frameCheck=[&]{
            exitContinuous=exitContinuous&&stablePresented()&&d.ctx.Get()==beforeExitContext&&d.hostGlass==beforeExitPresenter&&d.visual.Get()==beforeExitVisual;
            if(d.leaving&&d.intro>0.001f&&d.intro<.99f){
                fadingEditor=true;
                if(!d.ui.Items().empty())editorHitsDuringFade=true;
            }
        };
        click(bar.right - 38, bar.top + 28);
        pump(850);
        frameCheck={};
        m.coveMotion=priorEditorMotion;m.reduceMotion=priorEditorReduce;
        CHECK(fadingEditor&&!editorHitsDuringFade&&exitContinuous&&doneCalls==1);
        CHECK(compactSurface()&&stablePresented()&&WindowFromPoint(outside)!=d.hwnd);
        d.onDone={};
        auto formerEditorClick=[&](D2D1_RECT_F oldBar){
            const float x=(oldBar.left+oldBar.right)/2, y=(oldBar.top+oldBar.bottom)/2;
            const LPARAM lp=point(x,y);
            POINT client{static_cast<short>(LOWORD(lp)),static_cast<short>(HIWORD(lp))};
            if(d.HitNative(client.x,client.y))return false;
            POINT screenPoint=client;
            if(!ClientToScreen(d.hwnd,&screenPoint)||WindowFromPoint(screenPoint)==d.hwnd)return false;
            const int before=opened;
            click(x,y); // even a queued stale message cannot expand the tray
            return opened==before&&!d.Editing();
        };
        CHECK(formerEditorClick(bar));
        CHECK(!d.Editing() && m.islandWidth == 364 && m.deskLen == 220 && m.islandWidgetMask==18);
        const auto desktopGoal=d.Goal(0),appGoal=d.Goal(1);
        CHECK(desktopGoal.len==(float)m.islandWidth);
        CHECK(appGoal.len==(float)m.IslandDisplayWidth(true)&&appGoal.len<desktopGoal.len);
        CHECK(std::fabs(desktopGoal.ax-appGoal.ax)<.1f&&desktopGoal.ay==appGoal.ay);
        d.SetOverApp(true);pump(850);
        CHECK(std::fabs(d.drawnPose.len-appGoal.len)<.2f&&std::fabs(d.drawnPose.ax-desktopGoal.ax)<.2f);
        CHECK(formerEditorClick(bar));
        d.SetOverApp(false);pump(850);
        CHECK(std::fabs(d.drawnPose.len-desktopGoal.len)<.2f&&std::fabs(d.drawnPose.ax-desktopGoal.ax)<.2f);
        const int savedFill=m.islandAppMaterial;
        m.islandAppMaterial=d.spec.fillApps=DeskPill::kFillGlass;
        d.SetOverApp(true);d.Poke();pump(350);
        CHECK(d.hostGlassWanted && d.ctx && (d.hostGlass||d.visual));
        const auto appBefore=d.Goal();
        bool appsEntryContinuous=true,appsEntryFade=false;
        frameCheck=[&]{
            appsEntryContinuous=appsEntryContinuous&&stablePresented();
            appsEntryFade=appsEntryFade||(d.intro>.001f&&d.intro<.99f);
        };
        d.Edit(monitor,M::kEditFromApps);pump(350);
        frameCheck={};
        CHECK(appsEntryContinuous&&(m.InstantMotion()||appsEntryFade));
        CHECK(d.Ctx()==1 && d.FillNow()==DeskPill::kFillGlass && std::fabs(d.Goal().len-appBefore.len)<.1f);
        CHECK(d.hostGlassWanted && (d.hostGlass||d.visual));
        const auto formerAppBar=d.BarRect();
        bool appsExitContinuous=true;
        frameCheck=[&]{appsExitContinuous=appsExitContinuous&&stablePresented();};
        SendMessageW(d.hwnd,WM_KEYDOWN,VK_ESCAPE,0);pump(850);
        frameCheck={};
        CHECK(appsExitContinuous&&compactSurface()&&!d.Editing()&&std::fabs(d.Goal().len-appBefore.len)<.1f);
        CHECK(formerEditorClick(formerAppBar));
        // No-op Done is the important cache case: the compact polygon has
        // exactly the same coordinates as before editing.
        d.Edit(monitor,M::kEditFromApps);pump(350);
        const auto unchangedBar=d.BarRect();
        click(unchangedBar.right-38,unchangedBar.top+28);pump(850);
        CHECK(!d.Editing()&&formerEditorClick(unchangedBar));
        d.SetOverApp(false);pump(850);
        CHECK(formerEditorClick(unchangedBar));
        puts("Editor Done/Cancel restores the exact native click region across both contexts");
        printf("Compact glass: compositor backdrop %s; opaque fallback remains supported\n",d.HostBackdropReady()?"ready":"unavailable");
        m.islandAppMaterial=savedFill;d.SetOverApp(false);d.Poke();pump(350);
        CHECK(!d.hostGlassWanted && !d.HostBackdropReady() && d.ctx);
        // The real OLE target must take only COPY, stay compact, cancel safely and leave the original intact.
        const auto path=std::filesystem::path(verification::root)/L"compact-drop-fixture.txt";
        {std::ofstream out(path,std::ios::binary);out<<"Cove compact drop";}
        ComPtr<IShellItem> shelled;ComPtr<IDataObject> data;
        HR(SHCreateItemFromParsingName(path.c_str(),nullptr,IID_PPV_ARGS(&shelled)));
        HR(shelled->BindToHandler(nullptr,BHID_DataObject,IID_PPV_ARGS(&data)));
        CHECK(d.handOff && !m.compactDrop);
        m.compactDrop=1;
        int trayRequests=0;d.onDrag=[&]{++trayRequests;};
        POINTL dropPoint{};
        DWORD effect=DROPEFFECT_MOVE;
        HR(d.handOff->DragEnter(data.Get(),0,dropPoint,&effect));
        CHECK(effect==DROPEFFECT_NONE && !d.compactDropHover);
        effect=DROPEFFECT_COPY;
        HR(d.handOff->DragEnter(data.Get(),0,dropPoint,&effect));
        CHECK(effect==DROPEFFECT_COPY && d.compactDropHover && trayRequests==0);
        HR(d.handOff->DragLeave());
        CHECK(!d.compactDropHover && m.shelf.Items().empty());
        effect=DROPEFFECT_COPY;
        HR(d.handOff->DragEnter(data.Get(),0,dropPoint,&effect));
        HR(d.handOff->Drop(data.Get(),0,dropPoint,&effect));
        CHECK(effect==DROPEFFECT_COPY && !d.compactDropHover && d.compactDropAccepted && trayRequests==0);
        CHECK(m.shelf.Items().size()==1 && m.shelf.Items().front().files.size()==1 &&
              !m.shelf.Items().front().files.front().owned && std::filesystem::exists(path));
        m.shelf.Remove(m.shelf.Items().front().id,false);
        m.compactDrop=0;
        effect=DROPEFFECT_COPY;
        HR(d.handOff->DragEnter(data.Get(),0,dropPoint,&effect));
        CHECK(effect==DROPEFFECT_NONE && trayRequests==1);
        HR(d.handOff->DragLeave());
        pump(700);
        CHECK(!d.compactDropAt);
        puts("Real island window passed single-hover, click, capture cancellation, activity stability, picker, save and compact Shelf drop checks");
        // The contextual pill must honor the selected side, not just the
        // drawer. Use the real HWND region and the same synthetic click
        // helper as above; no personal desktop interaction is involved.
        const int edgeBefore=m.edge, haloBefore=m.haloEdge;
        const int posBefore=m.islandPos,appPosBefore=m.islandAppPos;
        const int appFloatBefore=m.islandAppFloat,appGapBefore=m.islandAppGap;
        m.haloEdge=-1;m.islandAppPos=820;m.islandAppFloat=0;
        d.SetOverApp(true);
        for(int edge:{1,2,0}){
            m.edge=edge;d.OnDisplayChange(monitor);pump(700);
            CHECK(d.drawnOnce&&d.spec.edge==edge);
            const auto pose=d.drawnPose;
            CHECK(pose.angle==(edge==1?-90.f:edge==2?90.f:0.f));
            const float cx=pose.ax+(edge==1?pose.thick/2:edge==2?-pose.thick/2:0.f);
            const float cy=pose.ay+(edge==0?pose.thick/2:0.f);
            auto xy=point(cx,cy);
            CHECK(d.HitNative((short)LOWORD(xy),(short)HIWORD(xy)));
            const auto priorOpen=opened;click(cx,cy);CHECK(opened==priorOpen+1);
            const auto bounds=d.Box(pose,0);
            if(edge==1)CHECK(bounds.left<2.f&&bounds.right<=pose.thick+2.f);
            if(edge==2)CHECK(bounds.right>d.MW-2.f&&bounds.left>=d.MW-pose.thick-2.f);
            if(edge==0)CHECK(bounds.top<2.f&&bounds.bottom<=pose.thick+2.f);
        }
        m.edge=edgeBefore;m.haloEdge=haloBefore;m.islandPos=posBefore;m.islandAppPos=appPosBefore;
        m.islandAppFloat=appFloatBefore;m.islandAppGap=appGapBefore;
        d.OnDisplayChange(monitor);pump(500);
        puts("Real HWND compact island follows Left, Right and Top; rotated region and click verified");
        const auto savedTrack=m.track;const bool oldHas=m.hasTrack;
        const int oldLyrics=m.islandLyrics,oldMusic=m.pillMusic,oldCustom=m.islandCustom,oldScale=m.islandLyricScale;
        const int oldAppWidth=m.islandAppWidth,oldAppPos=m.islandAppPos,oldArt=m.showArt,oldViz=m.vizOn;
        m.showArt=m.vizOn=1;
        // Exercise animated motion even on CI hosts that default to reduced motion;
        // restore the real preference after checking the actual transitions.
        const int oldReduced=m.reduceMotion,oldDrawerMotion=m.coveMotion;
        m.reduceMotion=0;m.coveMotion=0;
        m.islandLyrics=1;m.pillMusic=1;m.islandCustom=0;m.islandLyricScale=130;m.islandAppWidth=0;m.islandAppPos=1000;
        m.hasTrack=m.track.playing=m.track.music=true;
        m.track.title=L"Cove live transition fixture";m.track.artist=L"Fixture";m.track.album=L"Fixture";
        m.track.duration=1000000000;m.track.rate=0;m.track.position=10000000;m.track.stamp=GetTickCount64();
        const auto key=sys::LyricSrc::Key(m.track.title,m.track.artist,m.track.album,m.track.duration/1e7);
        const std::wstring longLine=L"Wait! Why does this original fixture need so much room, even when the island sits at the far right of the monitor?";
        const std::wstring shortLine=L"Ready? Yes!";
        CHECK(m.lyrics.VerifyFixture(key,L"[00:00.00]"+longLine+L"\n[00:08.00]"+shortLine));
        d.Measure(monitor);d.SetOverApp(true);d.FitWindow();d.Watch();pump(900);
        RECT envelope{};CHECK(GetWindowRect(d.hwnd,&envelope));
        const auto lyricBufW=d.bufW,lyricBufH=d.bufH;
        const float large=d.drawnPose.len;
        CHECK(d.frameLyric==longLine&&large>360.f);
        // A late automatic source must not replace the active line set.
        CHECK(m.lyrics.VerifyFixture(key,L"[00:00.00]A different original fixture!\n[00:08.00]Different? Yes."));
        int icon=0;CHECK(m.DeskItemText(M::kDLyrics,icon)==longLine);
        for(int cycle=0;cycle<6;++cycle){
            const bool shortNow=cycle%2==0;
            m.track.position=shortNow?90000000:10000000;m.track.stamp=GetTickCount64();
            int samples=0,moves=0,missing=0,overlap=0;bool valid=true;float previousArt=0,previousBars=0,maxArtStep=0,maxBarStep=0;
            auto sample=[&]{
                // Counts are incremented at the draw call, not inferred
                // from layout. Both lyric strings can occupy the same lane,
                // but only one may be painted with positive opacity.
                valid=valid&&d.midVisibleDraws<=1;
                if(d.midVisibleDraws==1)valid=valid&&(d.midVisibleText==longLine||d.midVisibleText==shortLine)&&d.midVisibleAlpha>0.f;
                auto art=std::find_if(d.placed.begin(),d.placed.end(),[](const auto& slot){return slot.kind==M::kDCover;});
                auto bars=std::find_if(d.placed.begin(),d.placed.end(),[](const auto& slot){return slot.kind==M::kDBars;});
                if(art==d.placed.end()||bars==d.placed.end()){valid=false;++missing;printf("Lyric decoration missing: cycle=%d art=%d bars=%d width=%.1f\n",cycle,(int)(art!=d.placed.end()),(int)(bars!=d.placed.end()),d.drawnPose.len);return;}
                const float ax=d.drawnPose.ax+art->x, bx=d.drawnPose.ax+bars->x;
                if(samples){maxArtStep=std::max(maxArtStep,std::fabs(ax-previousArt));maxBarStep=std::max(maxBarStep,std::fabs(bx-previousBars));valid=valid&&std::fabs(ax-previousArt)<220.f&&std::fabs(bx-previousBars)<220.f;
                    if(std::fabs(ax-previousArt)>.15f||std::fabs(bx-previousBars)>.15f)++moves;}
                previousArt=ax;previousBars=bx;++samples;
                for(size_t j=1;j<d.placed.size();++j)if(d.placed[j-1].x+d.placed[j-1].w>d.placed[j].x+.1f){valid=false;++overlap;}
            };
            sample();frameCheck=sample;d.Watch();pump(700);
            // A loaded virtualization runner can present slowly; wait for the
            // same geometric settle without changing any bounds or motion checks.
            for(int tick=0;d.Needs()&&tick<5;++tick)pump(100);
            frameCheck={};
            printf("Lyric motion %d: samples=%d moves=%d missing=%d overlap=%d max steps=%.2f/%.2f final=%.2f goal=%.2f\n",cycle,samples,moves,missing,overlap,maxArtStep,maxBarStep,d.drawnPose.len,d.Goal().len);
            CHECK(valid&&samples>=3&&moves>=2);
            RECT current{};CHECK(GetWindowRect(d.hwnd,&current)&&EqualRect(&current,&envelope)&&d.bufW==lyricBufW&&d.bufH==lyricBufH);
            CHECK(d.frameLyric==(shortNow?shortLine:longLine));
            CHECK(d.midVisibleDraws==1&&d.midVisibleText==d.frameLyric&&d.midVisibleAlpha>.95f);
            CHECK(d.drawnPose.len<=(d.MW+.1f)&&d.drawnPose.ax+d.drawnPose.len/2<=d.MW+.1f);
            if(shortNow)CHECK(d.drawnPose.len<large-15.f);else CHECK(std::fabs(d.drawnPose.len-large)<.5f);
            for(const auto& it:d.placed)CHECK(it.x>=-d.drawnPose.len/2+d.drawnPose.thick/2-.1f&&it.x+it.w<=d.drawnPose.len/2-d.drawnPose.thick/2+.1f);
        }
        // Rapid seek changes must remain exclusive at real draw time.
        bool exclusive=true;frameCheck=[&]{exclusive=exclusive&&d.midVisibleDraws<=1;};
        for(int i=0;i<8;++i){m.track.position=i%2?10000000:90000000;m.track.stamp=GetTickCount64();d.Watch();pump(30);}
        m.track.position=90000000;m.track.stamp=GetTickCount64();d.Watch();pump(700);
        CHECK(exclusive&&d.midVisibleDraws==1&&d.midVisibleText==shortLine);
        m.reduceMotion=1;m.track.position=10000000;d.Watch();pump(300);
        CHECK(exclusive&&d.midVisibleDraws==1&&d.midVisibleText==longLine&&!d.midFading);
        m.reduceMotion=0;m.track.playing=false;d.Watch();pump(300);
        CHECK(exclusive&&!d.midFading&&d.midVisibleText!=longLine);
        frameCheck={};
        m.track=savedTrack;m.hasTrack=oldHas;m.islandLyrics=oldLyrics;m.pillMusic=oldMusic;m.islandCustom=oldCustom;m.islandLyricScale=oldScale;m.islandAppWidth=oldAppWidth;m.islandAppPos=oldAppPos;m.showArt=oldArt;m.vizOn=oldViz;m.reduceMotion=oldReduced;m.coveMotion=oldDrawerMotion;
        m.compactLyricKey.clear();m.compactLyricDoc.reset();
        d.Measure(monitor);d.SetOverApp(false);d.FitWindow();d.Poke();pump(500);
        puts("Live HWND lyric source stability, six transitions and constant compositor envelope passed");
        puts("Cover and visualizer remained present and moved over multiple frames without overlapping");
        // Settings/hidden-island entry follows the same commit gate. The
        // HWND stays hidden until its prepared frame has real nonzero pixels.
        const int stillBefore=m.reduceMotion,fillBefore=m.islandMaterial;
        m.reduceMotion=1;m.islandMaterial=DeskPill::kFillTheme;
        d.Want(false,monitor,true);CHECK(!IsWindowVisible(d.hwnd));
        bool hiddenPrepared=false,hiddenSafe=true;int hiddenReadyCalls=0;
        d.entryPixelCheck=true;d.entryPixelAlpha=-1;
        d.onEditReady=[&]{++hiddenReadyCalls;hiddenSafe=hiddenSafe&&IsWindowVisible(d.hwnd)&&d.EditorOwnsScreen()&&d.entryPixelAlpha>=200;};
        frameCheck=[&]{if(d.entrySubmitted){hiddenPrepared=true;hiddenSafe=hiddenSafe&&!IsWindowVisible(d.hwnd)&&!d.EditorOwnsScreen()&&d.entryPixelAlpha>=200;}};
        d.Edit(monitor,M::kEditFromDesk);
        CHECK(!IsWindowVisible(d.hwnd)&&d.entryPending&&!d.EditorOwnsScreen());
        pump(650);frameCheck={};d.onEditReady={};d.entryPixelCheck=false;
        CHECK(hiddenPrepared&&hiddenSafe&&hiddenReadyCalls==1&&IsWindowVisible(d.hwnd)&&d.intro==1.f);
        SendMessageW(d.hwnd,WM_KEYDOWN,VK_ESCAPE,0);pump(500);
        CHECK(!d.Editing()&&compactSurface());
        m.reduceMotion=stillBefore;m.islandMaterial=fillBefore;
        puts("Editor entry readback, commit-gated ownership, stable compact section layout and hidden instant entry passed");
        const int oldStudio=m.studioKind,oldMotion=m.reduceMotion;
        const float oldTileW=m.tileAreaW,oldTileH=m.tileAreaH;
        m.studioKind=M::kStudioTiles;m.reduceMotion=0;m.tileAreaW=500.f;m.tileAreaH=160.f;
        d.Want(false,monitor,true);
        int studioReady=0,studioDone=0;bool studioValid=true;
        d.onEditReady=[&]{++studioReady;studioValid=studioValid&&d.EditorOwnsScreen()&&!d.entryPending&&d.intro>=.25f;};
        d.onStudioDone=[&]{++studioDone;studioValid=studioValid&&!d.Editing()&&!d.swapPending&&!IsWindowVisible(d.hwnd);};
        d.Studio(monitor);CHECK(d.entryPending&&!d.EditorOwnsScreen());
        pump(800);CHECK(studioReady==1&&studioValid&&d.studio&&d.intro==1.f);
        SendMessageW(d.hwnd,WM_KEYDOWN,VK_ESCAPE,0);pump(800);
        CHECK(studioDone==1&&studioValid&&!d.Editing());
        d.onEditReady={};d.onStudioDone={};m.studioKind=oldStudio;m.reduceMotion=oldMotion;m.tileAreaW=oldTileW;m.tileAreaH=oldTileH;
        puts("Widget studio commit-gated entry and post-present dismissal passed");
        return 0;
    }

    static int Run(M& m) {
        CHECK(m.deskLen == 220 && m.deskThick == 36 && !m.deskFloat && m.LongPill());
        DeskPill island(m);
        island.Measure(nullptr);
        CHECK(m.contextualIsland && m.IslandActivity() == M::kActNone && !m.contextPin);
        auto legacyLen=m.deskLen,legacyAppsLen=m.deskLenApps,legacyFill=m.deskFill;
        m.deskLen=8000;m.deskLenApps=5000;m.deskFill=2;
        island.Measure(nullptr);
        CHECK(island.Goal(0).len==360 && island.Goal(1).len==360 && island.FillNow()==DeskPill::kFillTheme);
        m.deskLen=legacyLen;m.deskLenApps=legacyAppsLen;m.deskFill=legacyFill;
        island.Measure(nullptr);
        CHECK(m.islandWidth==360 && island.Goal(0).len==island.Goal(1).len && island.Goal(0).len==360);
        CHECK(island.FillNow()==DeskPill::kFillTheme);
        auto rest=island.Goal();
        auto hover=island.QuickPose(rest,1);
        CHECK(hover.len==rest.len && hover.ax==rest.ax && hover.ay==rest.ay && hover.thick==rest.thick);
        CHECK(!cove::CompactVisible(false, true, false, false, false));
        CHECK(cove::CompactVisible(true, false, false, false, false));
        CHECK(!cove::CompactVisible(true, false, true, false, false)); // app pin must not override Home Hover
        CHECK(cove::CompactVisible(true,true,true,false,false));
        CHECK(cove::CompactVisible(false, true, true, false, false));
        CHECK(cove::CompactVisible(false, false, false, true, false));
        CHECK(!cove::CompactVisible(true, true, true, true, true));
        bool has = m.hasTrack, playing = m.track.playing;
        auto title = m.track.title;
        m.hasTrack = true; m.track.playing = true; m.track.title = L"Fixture track";
        CHECK(m.IslandMusic() && island.Available().count == 1 && island.Available().Current() == DeskPill::Quick::Music);
        CHECK(island.Has(M::kDMusic) && island.Has(M::kDClock) && island.Has(M::kDDate) && !island.Has(M::kDVolume));
        m.StartTimer(90);
        CHECK(m.IslandMusic() && m.IslandActivity() == M::kActTimer);
        m.islandMediaFirst=1;
        CHECK(m.IslandMusic() && m.IslandActivity()==M::kActTimer);
        m.islandMediaFirst=0;
        CHECK(island.Available().count == 1 && island.Available().Current() == DeskPill::Quick::Timer);
        CHECK(island.Has(M::kDClock)&&island.Has(M::kDDate)&&island.Has(M::kDMusic)&&island.Has(M::kDLiveTimer));
        island.onApp=true;
        CHECK(!island.Has(M::kDClock)&&island.Has(M::kDMusic)&&island.Has(M::kDLiveTimer));
        CHECK(island.Available().Current()==DeskPill::Quick::Music);
        int previousWidth=m.islandWidth;m.islandWidth=720;
        CHECK(m.IslandDisplayWidth(false)==720&&m.IslandDisplayWidth(true)<720);m.islandWidth=previousWidth;
        const std::wstring shortLine=L"A light in the rain",longLine=L"An original long test sentence with more words that must have room to breathe";
        float shortWidth=m.IslandLyricTextWidth(shortLine,true),longWidth=m.IslandLyricTextWidth(longLine,true);
        CHECK(shortWidth>0&&longWidth>shortWidth);
        int savedScale=m.islandLyricScale;m.islandLyricScale=150;
        CHECK(m.IslandLyricTextWidth(longLine,true)>longWidth);m.islandLyricScale=savedScale;
        const auto rec=sys::LyricSrc::Key(L"Song",L"Artist",L"Studio",240);
        CHECK(rec==sys::LyricSrc::Key(L"Song",L"Artist",L"Studio",240.1));
        CHECK(rec!=sys::LyricSrc::Key(L"Song",L"Artist",L"Live",240));
        CHECK(rec!=sys::LyricSrc::Key(L"Song",L"Artist",L"Studio",300));
        CHECK(rec!=sys::LyricSrc::Key(L"Song",L"Artist",L"Studio",0));
        CHECK(sys::LyricSrc::Key(L"a:b",L"c",L"d",240)!=sys::LyricSrc::Key(L"a",L"b:c",L"d",240));
        sys::Track pb;pb.playing=true;pb.stamp=1000;pb.position=10000000;pb.duration=1000000000;
        CHECK(pb.SetPlayingAt(false,1500)&&pb.position==15000000&&pb.stamp==1500);
        CHECK(!pb.SetPlayingAt(true,1400)&&!pb.playing);
        CHECK(pb.SetPlayingAt(true,1700)&&pb.position==15000000&&pb.stamp==1700);
        // Presentation must never collapse two transport identities or lyric keys.
        sys::Track tagged,plain;
        tagged.app=plain.app=L"Fixture";tagged.sourceId=plain.sourceId=L"fixture";
        tagged.artist=plain.artist=L"Fixture Artist";tagged.music=plain.music=true;
        tagged.title=L"Original (Official Music Video)";plain.title=L"Original";
        CHECK(tagged.DisplayTitle()==plain.DisplayTitle()&&tagged.title!=plain.title);
        CHECK(!tagged.SameRecording(plain));
        CHECK(sys::LyricSrc::Key(tagged.title,tagged.artist,L"",60)!=sys::LyricSrc::Key(plain.title,plain.artist,L"",60));
        sys::Track previous,next;
        previous.app=next.app=L"Fixture";previous.sourceId=next.sourceId=L"fixture-session";
        previous.title=L"First";next.title=L"Second";previous.artist=next.artist=L"Artist";
        previous.album=L"First album";next.album=L"Second album";
        previous.cover=std::make_shared<const std::vector<uint8_t>>(std::vector<uint8_t>{1,2,3});
        CHECK(!next.SameRecording(previous)&&!next.AcceptArtwork({1,2,3},previous));
        CHECK(next.AcceptArtwork({3,2,1},previous)&&!next.AcceptArtwork({},previous));
        next.album=previous.album;CHECK(next.SharedAlbum(previous)&&next.AcceptArtwork({1,2,3},previous));
        next.sourceId=L"other-provider";CHECK(!next.SharedAlbum(previous)&&!next.AcceptArtwork({1,2,3},previous));
        next=previous;CHECK(next.SameRecording(previous)&&next.cover==previous.cover);
        next.album=previous.album=L""; // video providers commonly leave album empty
        CHECK(next.SameRecording(previous)&&next.AcceptArtwork({1,2,3},previous,true));
        CHECK(!next.AcceptArtwork({1,2,3},previous,false)); // unknown duration, different actual session
        previous.duration=next.duration=2530000000LL;
        next.sourceId=L"replacement-session";CHECK(next.AcceptArtwork({1,2,3},previous,false));
        next.duration+=30000000;CHECK(!next.AcceptArtwork({1,2,3},previous,false));
        next.duration=previous.duration;
        next.title=L"Different video";CHECK(!next.AcceptArtwork({1,2,3},previous,true));
        const auto seekSave=m.track;const bool seekHas=m.hasTrack;const int seekDelay=m.outDelayMs;
        m.hasTrack=true;m.track.music=m.track.playing=true;m.track.title=L"Original seek fixture";m.track.artist=L"Fixture";m.track.album=L"";
        m.track.duration=600000000;m.track.stamp=0;m.track.position=0;
        auto seekKey=sys::LyricSrc::Key(m.track.title,m.track.artist,m.track.album,60);
        CHECK(m.lyrics.VerifyFixture(seekKey,L"[00:00.00]Start!\n[00:08.00]Middle?\n[00:16.00]End."));
        int seekIcon=0; m.outDelayMs=0;
        CHECK(m.DeskItemText(M::kDLyrics,seekIcon)==L"Start!");
        m.track.position=81000000;CHECK(m.DeskItemText(M::kDLyrics,seekIcon)==L"Middle?");
        m.track.position=161000000;CHECK(m.DeskItemText(M::kDLyrics,seekIcon)==L"End.");
        m.track.position=50000000;CHECK(m.DeskItemText(M::kDLyrics,seekIcon)==L"Start!");
        m.track.position=80500000;m.outDelayMs=200;CHECK(m.DeskItemText(M::kDLyrics,seekIcon)==L"Start!");
        m.outDelayMs=0;CHECK(m.DeskItemText(M::kDLyrics,seekIcon)==L"Middle?");
        m.track=seekSave;m.hasTrack=seekHas;m.outDelayMs=seekDelay;m.compactLyricKey.clear();m.compactLyricDoc.reset();

        m.track.playing=false;
        m.islandAppWidth=720;island.Measure(nullptr);
        const auto timing=island.Goal(1);
        CHECK(timing.len<160 && timing.len==m.IslandDisplayWidth(true));
        CHECK(std::fabs(timing.ax-island.Goal(0).ax)<.1f);
        m.islandAppWidth=0;m.track.playing=true;
        island.onApp=false;island.Measure(nullptr); // restore the desktop draft before the manual editor fixture
        // The full catalog owns each context: deselecting Music cannot leave a forced live bar.
        m.islandCustom=1;m.islandDeskItems={M::kDClock,M::kDLyrics};m.islandAppItems={M::kDMusic};
        CHECK(!m.IslandMusicFor(false)&&m.IslandMusicFor(true));
        CHECK(!island.Has(M::kDMusic)&&!island.Has(M::kDCover)&&!island.Has(M::kDBars)&&island.Has(M::kDLyrics));
        island.onApp=true;CHECK(island.Has(M::kDMusic)&&!island.Has(M::kDLyrics)&&!island.Has(M::kDBars));
        const auto clockless=M::CleanIslandItems({M::kDDate,M::kDLayoutPivot,M::kDTasks,M::kDTasks});
        CHECK(clockless==std::vector<int>({M::kDDate,M::kDLayoutPivot,M::kDTasks}));
        CHECK(M::CleanIslandItems({M::kDLayoutPivot,M::kDClock,M::kDTasks})==std::vector<int>({M::kDClock,M::kDTasks}));
        island.onApp=false;m.islandCustom=0;m.islandDeskItems.clear();m.islandAppItems.clear();
        const int previousMotion=m.coveMotion,previousReduced=m.reduceMotion,previousTransition=m.coveTransition;
        m.coveMotion=0;m.reduceMotion=0;m.coveTransition=2;
        CHECK(m.InstantPage()&&!m.InstantMotion());
        m.coveTransition=0;m.coveMotion=2;CHECK(m.InstantMotion()&&!m.InstantPage());
        m.coveMotion=0;m.reduceMotion=1;CHECK(m.InstantMotion()&&m.InstantPage());
        m.coveMotion=previousMotion;m.reduceMotion=previousReduced;m.coveTransition=previousTransition;
        m.StopTimer();
        m.track.playing = false;
        CHECK(!m.IslandMusic() && island.Available().Current() == DeskPill::Quick::Clock);
        CHECK(island.ContentItems() == M::IslandItems(cove::kIslandWidgetDefault));
        CHECK(island.Has(M::kDClock) && island.Has(M::kDDate) && island.Has(M::kWBattery));
        m.swAccum = 42000; // stopped after recording elapsed time
        CHECK(!m.swOn && m.Activity() == M::kActNone && m.IslandActivity() == M::kActWatch);
        CHECK(island.Available().count == 1 && island.Available().Current() == DeskPill::Quick::Watch);
        CHECK(island.Has(M::kDClock)&&island.Has(M::kDLiveWatch));
        int icon = 0;
        CHECK(m.DeskItemText(M::kDTimer, icon) == L"0:42" && icon == glyph::Watch);
        island.QuickAction(1);
        CHECK(m.swOn);
        m.SwReset();
        CHECK(island.Available().Current() == DeskPill::Quick::Clock);
        m.hasTrack = has; m.track.playing = playing; m.track.title = title;
        puts("Single contextual activity checks passed");
        island.editing = true;
        auto unified=island.SpecSnap();
        auto beforeUnified=sys::nums;
        island.Sh().len=420;
        island.spec.items=M::IslandItems(24); // next event + tasks
        island.SetPreview(true);
        CHECK(island.previewApps && island.Ctx()==1 && island.Goal(0).len==420);
        island.Sh().len=480;island.spec.appAuto=false;
        island.spec.fillApps=DeskPill::kFillGlass;island.spec.appPos=750;
        island.spec.items=M::IslandItems(2);
        island.Commit();
        CHECK(m.islandWidth==420 && m.deskLen==220 && sys::nums.at(L"CoveIslandWidth")==420);
        CHECK(m.islandAppWidth==480 && m.IslandDisplayWidth(true)==480 && m.IslandPositionFor(true)==750);
        CHECK(m.islandMaterial!=m.islandAppMaterial && m.islandAppMaterial==DeskPill::kFillGlass);
        CHECK(m.islandWidgetMask==24 && sys::nums.at(L"CoveIslandWidgets")==24 && m.islandAppWidgetMask==2);
        CHECK(m.IslandLayout(false)==M::IslandItems(24) && m.IslandLayout(true)==M::IslandItems(2));
        island.SpecLoad(unified);
        island.Commit();
        CHECK(m.islandWidth==360 && m.islandWidgetMask==cove::kIslandWidgetDefault);
        sys::nums=beforeUnified;
        m.islandAppWidth=0;m.islandAppHeight=m.islandAppCurve=m.islandAppGap=m.islandAppFloat=m.islandAppMaterial=m.islandAppPos=m.islandAppWidgetMask=-1;
        island.editing=false;
        m.contextualIsland=0; // explicitly chosen legacy layout remains saved and testable
        island.Measure(nullptr);
        island.editing = true;
        island.pose = island.Goal();
        auto saved = island.SpecSnap();
        auto prefs = sys::nums;
        auto strings = sys::texts;
        island.Sh().len = 278;
        island.Sh().curve = 40;
        island.Preview();
        island.SetPreview(true);
        island.Sh().curve = 80;
        island.Preview();
        auto changed = island.SpecSnap();
        island.SpecLoad(saved);
        CHECK(island.Sh().curve == 100 && island.Sh().len == 220 && !island.previewApps);
        island.SpecLoad(changed);
        CHECK(island.Sh().curve == 80 && island.Sh().len == 220 && island.previewApps);
        CHECK(sys::nums == prefs && sys::texts == strings);
        island.Commit();
        CHECK(m.deskCurve == 40 && m.deskCurveApps == 80 && m.deskLenApps == 220 && m.deskLen == 278);
        CHECK(sys::nums.at(L"DeskCurveApps") == 80 && sys::nums.at(L"DeskLenApps") == 220);
        island.SpecLoad(saved);
        island.Commit();
        sys::nums = prefs;
        sys::texts = strings;
        m.contextualIsland=1;
        island.editing=false;
        for (int scale : {100, 150, 200}) {
            for (bool light : {false, true}) {
                for (int mode : {-1, 0, 1, 2, 3, 4, 5, 6, 7}) {
                    CHECK(Paint(m, scale, light, mode) == 0);
                }
            }
        }
        CHECK(Paint(m,100,false,8)==0);
        CHECK(Paint(m,100,false,9)==0);
        CHECK(Paint(m,100,false,10)==0);
        CHECK(Paint(m,150,false,11)==0);
        puts("Island preview, persistence and render checks passed");
        return 0;
    }

    static int Paint(M& m, int scale, bool light, int mode) {
        int savedIslandWidth=m.islandWidth,savedAppWidth=m.islandAppWidth;if(mode>=6)m.islandWidth=720;
        if(mode==8)m.islandAppWidth=720;
        DeskPill d(m);
        d.Measure(nullptr);
        d.MW = mode>=6?900.f:scale == 150 ? 400.f : 600.f;
        d.MH = mode==9?500.f:d.editing || (mode >= 0 && mode < 3) ? 356.f : 100.f;
        d.monitor = d.work = {0, 0, (LONG)d.MW, (LONG)d.MH};
        d.scale = 1;
        d.editing = (mode >= 0 && mode <= 2)||mode==9;
        d.tray = mode==9?3:d.editing ? (mode==1?1:2) : mode;
        d.onApp=mode==7||mode==8||mode>=10;
        if(mode==9){d.spec.split=true;d.previewIdle=true;d.spec.items={M::kDDate,M::kDClock,M::kDMusic,M::kDLyrics,M::kDCover,M::kDBars,M::kWWeather,M::kDTasks};}
        d.pose = d.Goal();
        d.intro = 1;
        d.editRun = 1;
        UINT w = (UINT)(d.MW * scale / 100), h = (UINT)(d.MH * scale / 100);
        float dpi = 96.f * scale / 100;
        ComPtr<IWICBitmap> bmp;
        HR(gfx::Wic()->CreateBitmap(w, h, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, &bmp));
        ComPtr<ID2D1RenderTarget> rt;
        auto prop = D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE,
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), dpi, dpi);
        HR(gfx::D2D()->CreateWicBitmapRenderTarget(bmp.Get(), prop, &rt));
        d.canvas = std::make_unique<Canvas>(rt.Get());
        Seed seed;
        seed.look = light ? 1 : 3;
        seed.rgb = light ? 0x2F63E0 : 0x5B8CFF;
        seed.bg = light ? 0xF7F7F9 : 0x0B0B0D;
        Theme t = Theme::From(seed);
        rt->BeginDraw();
        rt->Clear(D2D1::ColorF(0, 0, 0, 0));
        d.ui.Begin(*d.canvas, Input{}, .016f, 2.);
        const auto savedTrack = m.track;
        const bool savedHasTrack = m.hasTrack;
        const int savedViz = m.vizOn, savedMotion = m.reduceMotion;
        const int savedLyrics=m.islandLyrics,savedMusic=m.pillMusic,savedLyricScale=m.islandLyricScale;
        const std::wstring longLyric=L"Wait! Why does this original test line need so much room: it contains many words, a comma, and a final question mark?";
        const std::wstring shortLyric=L"Ready? Yes!";
        if (mode >= 5 && mode<=7) {
            m.hasTrack = m.track.playing = true;
            m.track.title = L"Playback fixture";
            m.track.artist = L"Media test";
            m.track.canNext = true;
            m.vizOn = 1;
            m.reduceMotion = 0;
            for (int i = 0; i < 4; ++i) d.bars[i] = .22f + .16f * i;
            CHECK(d.Available().count == 1 && d.Available().Current() == DeskPill::Quick::Music);
        }
        if (mode >= 3 && mode<=7) {
            if (mode == 4 || mode>=6) m.StartFocus(25, 5), m.StartTimer(88);
            if(mode==4){m.hasTrack=m.track.playing=true;m.track.title=L"Playback fixture";}
            d.ShowQuick(true);
            CHECK(!d.peekRoom);
            d.pose = d.QuickPose(d.pose, 1);
            if(mode>=6)d.pose=d.Goal();
            CHECK(d.pose.len== (mode==6?720.f:mode==7?(float)m.IslandDisplayWidth(true):360.f) && d.pose.thick == m.islandHeight);
        }
        if(mode==8){m.hasTrack=false;m.track.playing=false;m.StartTimer(127);d.pose=d.Goal();}
        if(mode>=10){
            m.islandWidth=360;m.islandAppWidth=0;m.islandLyrics=1;m.pillMusic=1;m.islandLyricScale=130;
            d.spec.appAuto=true;d.spec.appPos=1000;d.spec.shape[0].len=d.spec.shape[1].len=360;
            m.hasTrack=m.track.playing=m.track.music=true;m.track.title=L"Original test";m.track.artist=L"Fixture";m.track.album=L"Fixture";
            m.track.duration=1000000000;m.track.position=10000000;m.track.stamp=GetTickCount64();
            const auto rec=sys::LyricSrc::Key(m.track.title,m.track.artist,m.track.album,m.track.duration/1e7);
            CHECK(m.lyrics.VerifyFixture(rec,L"[00:00.00]"+longLyric+L"\n[00:08.00]"+shortLyric));
            int lyricIcon=0;CHECK(m.DeskItemText(M::kDLyrics,lyricIcon)==longLyric);
            const auto expanded=d.Goal();
            CHECK(expanded.len>360&&expanded.ax+expanded.len/2<=d.MW+.1f);
            if(mode==11){
                // Begin a long-to-short transition and ensure the current geometry
                // stays on screen while the outgoing line is being drawn.
                d.pose=expanded;d.DrawPill(t,d.pose,1);
                m.track.position=90000000;m.track.stamp=GetTickCount64();d.relay=true;
                CHECK(m.DeskItemText(M::kDLyrics,lyricIcon)==shortLyric);
                CHECK(d.Goal().len<expanded.len);
                d.pose=d.Goal();rt->SetTransform(D2D1::IdentityMatrix());rt->Clear(D2D1::ColorF(0,0,0,0));
            }else d.pose=expanded;
        }
        d.DrawPill(t, d.pose, 1);
        if(mode>=10){
            auto lyric=std::find_if(d.placed.begin(),d.placed.end(),[](const auto& item){return item.kind==M::kDLyrics;});
            CHECK(lyric!=d.placed.end()&&lyric->text==(mode==10?longLyric:shortLyric));
            for(const auto& it:d.placed)CHECK(it.x>=-d.pose.len/2+d.pose.thick/2-.1f&&it.x+it.w<=d.pose.len/2-d.pose.thick/2+.1f);
            for(size_t i=1;i<d.placed.size();++i)CHECK(d.placed[i-1].x+d.placed[i-1].w<=d.placed[i].x+.1f);
            m.islandLyrics=savedLyrics;m.pillMusic=savedMusic;m.islandLyricScale=savedLyricScale;m.track=savedTrack;m.hasTrack=savedHasTrack;
        }
        if(mode==8){
            CHECK(d.pose.len<160&&d.placed.size()==1&&d.placed[0].kind==M::kDLiveTimer);
            CHECK(std::fabs(d.placed[0].x+d.placed[0].w/2)<.1f);
            m.StopTimer();m.hasTrack=savedHasTrack;m.track=savedTrack;
        }
        if(mode==9){
            CHECK(d.placed.size()==d.spec.items.size());
            for(size_t i=1;i<d.placed.size();++i)CHECK(d.placed[i-1].x+d.placed[i-1].w<=d.placed[i].x+.1f);
        }
        if (mode < 3) {
            CHECK(std::any_of(d.placed.begin(),d.placed.end(),[](const auto& item){return item.kind==M::kDClock;}));
            CHECK(std::any_of(d.placed.begin(),d.placed.end(),[](const auto& item){return item.kind==M::kDDate;}));
            CHECK(d.placed.size()>=2 && d.placed.size()<=3);
        }
        if (mode == 4) {
            CHECK(d.Available().count == 1 && d.Available().Current() == DeskPill::Quick::Timer);
            CHECK(d.QuickHit({d.pose.ax + 84, 28}) == 0);
            CHECK(d.Has(M::kDClock)&&d.Has(M::kDMusic)&&d.Has(M::kDLiveTimer)&&d.Has(M::kDLiveFocus));
            CHECK(std::any_of(d.placed.begin(),d.placed.end(),[](const auto& item){return item.kind==M::kDClock;}));
            CHECK(std::any_of(d.placed.begin(),d.placed.end(),[](const auto& item){return item.kind==M::kDMusic;}));
            CHECK(std::any_of(d.placed.begin(),d.placed.end(),[](const auto& item){return item.kind==M::kDLiveTimer;}));
            CHECK(std::any_of(d.placed.begin(),d.placed.end(),[](const auto& item){return item.kind==M::kDLiveFocus;}));
            for(size_t i=1;i<d.placed.size();++i)CHECK(d.placed[i-1].x+d.placed[i-1].w<=d.placed[i].x+0.1f);
            CHECK(d.QuickHit({d.pose.ax + 134, 28}) == 0);
            d.QuickAction(1);
            d.QuickAction(2);
            CHECK(m.timerPaused && m.TimerSeconds() == 148);
            m.StopTimer();
            CHECK(d.Available().count == 1 && d.Available().Current() == DeskPill::Quick::Focus);
            d.QuickAction(1);
            d.QuickAction(2);
            CHECK(m.focusPaused && m.focusLen == 1560000);
            m.StopFocus();
            m.StopTimer();
            m.track=savedTrack;m.hasTrack=savedHasTrack;
        }
        if(mode>=6&&mode<=7){
            auto shown=[&](int kind){return std::any_of(d.placed.begin(),d.placed.end(),[&](const auto& item){return item.kind==kind;});};
            CHECK(shown(M::kDMusic)&&shown(M::kDLiveTimer)&&shown(M::kDLiveFocus));
            CHECK(shown(M::kDClock)==(mode==6)&&shown(M::kDDate)==(mode==6));
            for(size_t i=1;i<d.placed.size();++i)CHECK(d.placed[i-1].x+d.placed[i-1].w<=d.placed[i].x+.1f);
            m.StopFocus();m.StopTimer();
        }
        if (mode >= 5 && mode<=7) {
            m.track = savedTrack;
            m.hasTrack = savedHasTrack;
            m.vizOn = savedViz;
            m.reduceMotion = savedMotion;
        }
        if (d.editing) {
            d.DrawGrips(t);
            d.DrawBar(t);
        }
        d.ui.End(); // Ui::Items exposes the committed, double-buffered hit list.
        if(d.editing && d.tray==1){
            CHECK(std::count_if(d.ui.Items().begin(),d.ui.Items().end(),[](const auto& hit){
                for(int i=0;i<cove::kIslandWidgetCount;++i)if(hit.id==Ui::Id("dk.idle.widget",i))return true;
                return false;
            })==cove::kIslandWidgetCount);
        }
        std::set<unsigned> ids;
        for (const auto& hit : d.ui.Items()) {
            CHECK(ids.insert(hit.id).second);
            CHECK(hit.r.left >= 0 && hit.r.top >= 0 && hit.r.right <= d.MW && hit.r.bottom <= d.MH);
            CHECK(Width(hit.r) > 0 && Height(hit.r) > 0);
        }
        HR(rt->EndDraw());
        auto path = L"build\\island-" + std::to_wstring(scale) + (light ? L"-light-" : L"-dark-") + std::to_wstring(mode + 1) + L".png";
        CHECK(SaveBitmap(bmp.Get(), w, h, path) == 0);
        m.islandWidth=savedIslandWidth;m.islandAppWidth=savedAppWidth;
        return 0;
    }
};

int FieldLayoutChecks(){
    constexpr UINT width=200,height=92;
    ComPtr<IWICBitmap> bmp;
    HR(gfx::Wic()->CreateBitmap(width,height,GUID_WICPixelFormat32bppPBGRA,WICBitmapCacheOnLoad,&bmp));
    ComPtr<ID2D1RenderTarget> rt;
    HR(gfx::D2D()->CreateWicBitmapRenderTarget(bmp.Get(),D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM,D2D1_ALPHA_MODE_PREMULTIPLIED),96.f,96.f),&rt));
    Canvas c(rt.Get());Ui ui;Theme t=Theme::From(Seed{});cove::FindEdit edit;
    auto frame=[&](double seconds,bool active,bool calm){
        c.NewFrame();rt->BeginDraw();rt->Clear(Color::Rgb(0).D2D());ui.Begin(c,Input{},.016f,seconds,calm);
        const auto id=Ui::Id("test.caret");ui.Button(id,Rect(12,10,164,46));
        cove::text_entry::Draw(ui,t,id,Rect(22,10,144,46),L"",edit,active,L"",Weight::Regular,16.f,Color::Rgb(0xffffff));
        ui.End();return SUCCEEDED(rt->EndDraw());
    };
    auto pixels=[&](int& lo,int& hi,int& left,int& right){
        std::vector<BYTE> raw(width*height*4);WICRect all{0,0,static_cast<INT>(width),static_cast<INT>(height)};
        if(FAILED(bmp->CopyPixels(&all,width*4,static_cast<UINT>(raw.size()),raw.data())))return false;
        lo=static_cast<int>(height);hi=-1;left=static_cast<int>(width);right=-1;
        for(UINT y=0;y<height;++y)for(UINT x=0;x<width;++x){
            if(raw[(y*width+x)*4+2]<=48)continue;
            lo=(std::min)(lo,static_cast<int>(y));hi=(std::max)(hi,static_cast<int>(y));
            left=(std::min)(left,static_cast<int>(x));right=(std::max)(right,static_cast<int>(x));
        }
        return true;
    };
    int lo=0,hi=0,left=0,right=0;
    CHECK(frame(2.,true,false)&&pixels(lo,hi,left,right));
    CHECK(hi>=lo&&hi-lo+1<=20&&lo>18&&hi<48&&left>=21&&right-left+1<=2);
    CHECK(!ui.Ambient()); // blinking is one deadline, not a 30-fps ambient loop
    const unsigned blink=GetCaretBlinkTime();
    if(blink&&blink!=INFINITE&&blink<10000){
        CHECK(ui.CaretWakeMs()>0);
        CHECK(frame(2.+double(blink)*.0015,true,false)&&pixels(lo,hi,left,right)&&hi<lo);
    }
    CHECK(frame(20.,false,false)&&pixels(lo,hi,left,right)&&hi<lo&&!ui.CaretWakeMs());
    CHECK(frame(21.,true,true)&&pixels(lo,hi,left,right)&&hi>=lo&&!ui.CaretWakeMs());
    return 0;
}
int WeatherStatusChecks(){
    constexpr UINT width=430,height=300;
    ComPtr<IWICBitmap> bmp;
    HR(gfx::Wic()->CreateBitmap(width,height,GUID_WICPixelFormat32bppPBGRA,WICBitmapCacheOnLoad,&bmp));
    ComPtr<ID2D1RenderTarget> rt;
    HR(gfx::D2D()->CreateWicBitmapRenderTarget(bmp.Get(),D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM,D2D1_ALPHA_MODE_PREMULTIPLIED),96.f,96.f),&rt));
    Canvas c(rt.Get());c.Listen(true);Theme t=Theme::From(Seed{});
    faces::Host host{};host.wxValid=true;host.wxCode=45;host.tempC=1;host.place=L"Synthetic city";
    for(const auto dims:{std::pair{148.f,100.f},std::pair{216.f,148.f},std::pair{320.f,216.f}}){
        const auto tile=Rect(10,10,dims.first,dims.second);
        c.NewFrame();rt->BeginDraw();rt->Clear(t.bg.D2D());
        faces::Draw(c,t,faces::Find("wx.status"),1,tile,host);
        HR(rt->EndDraw());
        const auto& words=c.Words();
        const Canvas::Word* temp=nullptr;const Canvas::Word* fog=nullptr;const Canvas::Word* place=nullptr;const Canvas::Word* icon=nullptr;
        int icons=0;
        for(const auto& word:words){
            if(word.glyph==glyph::Fog){icon=&word;++icons;}
            if(word.text==L"1°")temp=&word;
            if(word.text.starts_with(L"Fog"))fog=&word;
            if(word.text==host.place)place=&word;
            CHECK(word.r.left>=tile.left&&word.r.right<=tile.right+.01f&&word.r.top>=tile.top&&word.r.bottom<=tile.bottom+.01f);
        }
        CHECK(temp&&fog&&place&&icon&&icons==1);
        CHECK(place->r.bottom<=temp->r.top&&temp->r.right<icon->r.left&&icon->r.bottom<=fog->r.top);
    }
    return 0;
}

int CalendarWeatherRowChecks(M& m,Config& cfg){
    const auto oldWx=m.wx;const bool oldWeather=cfg.weather,oldForecast=m.calForecast,oldFresh=m.calFresh,
        oldAgenda=m.calAgenda,oldLinks=m.calLinks;const int oldFahr=m.fahr;
    cfg.weather=true;m.wx.valid=true;m.wx.code=45;m.wx.tempC=1;m.wx.isDay=true;m.wx.nDays=1;m.fahr=0;
    m.calForecast=false;m.calAgenda=false;m.calLinks=false;m.calFresh=true;
    for(const UINT w:{900u,400u}){
        const UINT h=w==900?480u:730u;
        ComPtr<IWICBitmap> bmp;
        HR(gfx::Wic()->CreateBitmap(w,h,GUID_WICPixelFormat32bppPBGRA,WICBitmapCacheOnLoad,&bmp));
        ComPtr<ID2D1RenderTarget> rt;
        HR(gfx::D2D()->CreateWicBitmapRenderTarget(bmp.Get(),D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE,
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM,D2D1_ALPHA_MODE_PREMULTIPLIED),96.f,96.f),&rt));
        Canvas c(rt.Get());c.Listen(true);Ui ui;Theme t=Theme::From(Seed{});
        rt->BeginDraw();rt->Clear(t.bg.D2D());ui.Begin(c,Input{},.016f,2.);
        PageCtx p{ui,m,t,t,nullptr,nullptr,1,Rect(10,10,static_cast<float>(w)-20,static_cast<float>(h)-20)};
        DrawCalendar(p,1);ui.End();HR(rt->EndDraw());
        const Canvas::Word *icon=nullptr,*temp=nullptr,*fog=nullptr,*credit=nullptr;
        for(const auto& word:c.Words()){
            if(word.glyph==glyph::Fog)icon=&word;
            if(word.text==L"1\u00b0")temp=&word;
            if(word.text==L"Fog")fog=&word;
            if(word.text==L"Open-Meteo")credit=&word;
        }
        CHECK(icon&&temp&&fog&&credit);
        CHECK(std::fabs((icon->r.top+icon->r.bottom)-(temp->r.top+temp->r.bottom))<.1f);
        CHECK(icon->r.top>=temp->r.top&&icon->r.bottom<=temp->r.bottom&&temp->r.bottom<=credit->r.top);
        CHECK(temp->r.right<=fog->r.left);
        if(w==900)CHECK(SaveBitmap(bmp.Get(),w,h,L"build\\900-CalendarWeatherRow.png")==0);
    }
    m.wx=oldWx;cfg.weather=oldWeather;m.calForecast=oldForecast;m.calFresh=oldFresh;
    m.calAgenda=oldAgenda;m.calLinks=oldLinks;m.fahr=oldFahr;
    puts("Calendar forecast row icon aligned above attribution at wide and narrow widths");
    return 0;
}
int HeaderMotionChecks(M& m){
    ComPtr<IWICBitmap> bitmap;
    HR(gfx::Wic()->CreateBitmap(960,400,GUID_WICPixelFormat32bppPBGRA,WICBitmapCacheOnLoad,&bitmap));
    ComPtr<ID2D1RenderTarget> target;
    auto props=D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM,D2D1_ALPHA_MODE_PREMULTIPLIED));
    HR(gfx::D2D()->CreateWicBitmapRenderTarget(bitmap.Get(),props,&target));
    const auto theme=Theme::From(Seed{});
    Canvas canvas(target.Get());Ui ui;
    const int old=m.sideNav;m.sideNav=1;
    const D2D1_RECT_F rails{18,70,942,382};
    const int ids[]={M::kPgHome,M::kPgToday,M::kPgShelf,M::kPgControls,M::kPgClassic,M::kPgScenes};
    for(int sample=0;sample<=20;++sample){
        const float phase=static_cast<float>(sample<=10?sample:20-sample)/10.f;
        target->BeginDraw();target->Clear(theme.bg.D2D());
        ui.Begin(canvas,Input{},.016f,2.+sample*.016);PageCtx p{ui,m,theme,theme,nullptr,nullptr,1,{14,0,946,58}};
        CHECK(cove::Header(p,M::kPgControls,&rails,phase)==-1);ui.End();HR(target->EndDraw());
        std::vector<D2D1_RECT_F> hits;
        for(int id:ids){
            int count=0;D2D1_RECT_F rect{};
            for(const auto& hit:ui.Items())if(hit.id==Ui::Id("cv.nav",id)){++count;rect=hit.r;}
            CHECK(count==1&&Width(rect)>0&&Height(rect)>0);hits.push_back(rect);
        }
        for(auto extra:{Ui::Id("cv.h",2),Ui::Id("cv.nav",M::kPgLinks)}){
            int count=0;D2D1_RECT_F rect{};
            for(const auto& hit:ui.Items())if(hit.id==extra){++count;rect=hit.r;}
            CHECK(count==1&&Width(rect)>0&&Height(rect)>0);hits.push_back(rect);
        }
        for(size_t a=0;a<hits.size();++a)for(size_t b=a+1;b<hits.size();++b)
            CHECK(std::min(hits[a].right,hits[b].right)<=std::max(hits[a].left,hits[b].left)+.05f||
                  std::min(hits[a].bottom,hits[b].bottom)<=std::max(hits[a].top,hits[b].top)+.05f);
    }
    m.sideNav=old;
    // Real drawing path: one click starts only one finite cue, all hitboxes and
    // the render target transform remain unchanged; calm mode skips the cue.
    {
        Ui cueUi;
        const auto gear=Ui::Id("native.motion.gear"),wifi=Ui::Id("native.motion.wifi");
        auto draw=[&](double now,uint32_t fire,bool calm){
            target->BeginDraw();target->Clear(theme.bg.D2D());
            cueUi.Begin(canvas,Input{},.016f,now,calm);
            if(fire)cueUi.Fire(fire);
            w::IconBtn(cueUi,theme,gear,{70,45},36,glyph::Settings,18);
            w::IconBtn(cueUi,theme,wifi,{130,45},36,glyph::Wifi,18);
            const bool busy=cueUi.Busy();
            cueUi.End();if(FAILED(target->EndDraw()))return 2;
            return busy?1:0;
        };
        CHECK(draw(10,gear,false)==1);
        CHECK(draw(10.11,0,false)==1);
        CHECK(cueUi.Items().size()==2&&cueUi.HitAt({70,45})==gear&&cueUi.HitAt({130,45})==wifi);
        CHECK(SaveBitmap(bitmap.Get(),960,400,L"build\\MotionCueMid.png")==0);
        CHECK(draw(10.23,0,false)==0);
        CHECK(draw(11,gear,true)==1); // Fire itself requests one frame, not a cue.
        CHECK(draw(11.05,0,true)==0);
        CHECK(draw(12,wifi,false)==1); // input frame, not a motion cue
        CHECK(draw(12.05,0,false)==0); // Wi-Fi has no extra animation frames
        CHECK(draw(12.1,gear,false)==1); // gear still turns
        CHECK(draw(12.2,0,false)==1);
        CHECK(draw(12.33,0,false)==0);
        for(int g:{glyph::Wifi,glyph::WifiOff,glyph::Bluetooth,glyph::BluetoothOff,glyph::Network,glyph::Tune}){
            cueUi.Begin(canvas,Input{},.016f,13.);
            CHECK(w::IconCue(cueUi,g,gear,true)<0.f);
            CHECK(!cueUi.Busy());
            cueUi.End();
        }
    }
    puts("Six real navigation button hit rectangles and bounded icon cues passed");
    return 0;
}

int Render(M &m, int id, UINT w, UINT h, const wchar_t *variant = nullptr, int scale = 100, bool light = false, uint32_t action=0) {
    UINT pw = w * scale / 100, ph = h * scale / 100;
    float dpi = 96.f * scale / 100;
    ComPtr<IWICBitmap> bmp;
    HR(gfx::Wic()->CreateBitmap(pw, ph, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, &bmp));
    ComPtr<ID2D1RenderTarget> rt;
    auto prop = D2D1::RenderTargetProperties(
        D2D1_RENDER_TARGET_TYPE_SOFTWARE, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), dpi, dpi);
    HR(gfx::D2D()->CreateWicBitmapRenderTarget(bmp.Get(), prop, &rt));
    Seed seed;
    seed.look = 3;
    seed.rgb = 0x5B8CFF;
    seed.bg = 0x0B0B0D;
    if (light) { seed = theme::FromCol(Color::Rgb(0x2F63E0)); seed.look = 1; }
    Theme t = Theme::From(seed);
    Ui ui;
    Canvas c(rt.Get());
    const bool themes=id==-1 && m.settingsThemes;
    const bool nowMedia=variant&&std::wstring(variant).starts_with(L"NowMedia");
    const bool mediaReview=variant&&std::wstring(variant).starts_with(L"FinalMedia");
    const bool sourceHover=variant&&std::wstring(variant).starts_with(L"FinalMediaSourceHover");
    const bool systemActions=variant&&std::wstring(variant)==L"SystemActionsReview";
    if(themes||nowMedia||systemActions||mediaReview)c.Listen(true);
    if(systemActions||id==M::kPgLinks)ui.Listen(true);
    const auto savedTiles=m.tiles;
    if(id==M::kPgClassic && m.dashboardInsights)ui.Listen(true);
    rt->BeginDraw();
    rt->Clear(t.bg.D2D());
    ui.Begin(c, Input{}, 0.016f, 2.);
    PageCtx p{ui, m, t, t, nullptr, nullptr, 1, {14, 0, w - 14.f, 58}};
    CHECK(cove::Header(p, id) == -1);
    c.Line({20, 58}, {w - 20.f, 58}, t.line, 1, false);
    p.area = {18, 70, w - 18.f, h - 18.f};
    if(m.SideNavigation((float)w)){
        CHECK(cove::SideRail(p,id)==-1);
        p.area.left+=cove::SideRailInset+8;p.area.right-=cove::SideRailInset+8;
    }
    if(action)ui.Fire(action);
    if(variant&&std::wstring(variant)==L"CalendarSpacing"){m.calFresh=true;m.calForecast=m.calLinks=m.calAgenda=false;DrawCalendar(p,1);}
    else if (id == -1) DrawSettings(p, 1);
    else if (id == M::kPgMedia) DrawMedia(p);
    else if (id == M::kPgShelf)
        DrawShelf(p);
    else if (id == M::kPgClassic)
        DrawHome(p);
    else if (id == M::kPgTools)
        DrawTools(p);
    else if(id==M::kPgNetwork)DrawNet(p);
    else
        cove::Page(p, id);
    if(id==M::kPgLinks){
        const bool opened=variant&&std::wstring(variant)==L"LaunchOpen";
        if(opened)CHECK(p.wantClose&&p.wantWebUri==m.launchLinks.front().url);
        else CHECK(p.wantWebUri.empty());
    }
    ui.End(); // Commit nextHits before inspecting registered controls.
    if(id==M::kPgLinks)CHECK(std::none_of(ui.Items().begin(),ui.Items().end(),[](const auto& hit){
        return hit.id==Ui::Id("launch.up")||hit.id==Ui::Id("launch.down");
    }));
    if(variant&&(std::wstring(variant)==L"QuickEditEnterFrame"||std::wstring(variant)==L"QuickEditDoneFrame")){
        const bool enter=std::wstring(variant)==L"QuickEditEnterFrame";
        const bool oldEditorRow=std::any_of(ui.Items().begin(),ui.Items().end(),[](const auto& hit){return hit.id==Ui::Id("cv.action",450);});
        CHECK(m.nowShortcutEdit==enter&&oldEditorRow!=enter); // one coherent mode per rendered frame
    }
    if(m.SideNavigation((float)w)){
        const int railIds[]={M::kPgHome,M::kPgToday,M::kPgShelf,M::kPgControls,M::kPgClassic,M::kPgScenes};
        for(int i=0;i<6;++i){
            auto hit=std::find_if(ui.Items().begin(),ui.Items().end(),[&](const auto& item){return item.id==Ui::Id("cv.nav",railIds[i]);});
            CHECK(hit!=ui.Items().end());
            CHECK(std::fabs(hit->r.top-(75.f+(i%3)*60.f))<.1f);
            CHECK(hit->r.bottom<=h-18.f);
        }
    }
    std::set<unsigned> ids;
    for (const auto &hit : ui.Items()) {
        CHECK(ids.insert(hit.id).second);
        if (hit.r.bottom > h + 1 || hit.r.right > w + 1)
            return printf("Overflow %d %g %g\n", id, hit.r.right, hit.r.bottom);
    }
    CHECK(!ids.count(Ui::Id("cv.logo")));
    if(mediaReview){
        CHECK((ids.count(Ui::Id("md.seek"))!=0)==(m.hasTrack&&m.track.canSeek&&m.track.duration>0));
        const auto sourceId=Ui::Id("md.source.choice");
        const auto source=std::find_if(ui.Items().begin(),ui.Items().end(),[&](const auto& item){return item.id==sourceId;});
        const std::wstring sourceText=(m.hasTrack?m.track.app:L"Sources")+(m.mediaPin.empty()?L" \u00b7 Auto":L" \u00b7 Pinned")+L"  \u25be";
        const auto word=std::find_if(c.Words().begin(),c.Words().end(),[&](const auto& item){return item.text==sourceText;});
        const auto title=std::find_if(c.Words().begin(),c.Words().end(),[&](const auto& item){return item.text==m.track.title;});
        CHECK(source!=ui.Items().end()&&word!=c.Words().end()&&title!=c.Words().end());
        const auto chip=source->r;
        CHECK(Width(chip)<=std::ceil(c.Measure(sourceText,Weight::Medium,11.f))+13.1f);
        CHECK(std::fabs(word->r.left-chip.left-6.f)<.1f&&std::fabs(chip.right-word->r.right-6.f)<.1f);
        CHECK(std::fabs(word->r.top-chip.top-2.f)<.1f&&std::fabs(chip.bottom-word->r.bottom-2.f)<.1f);
        CHECK(chip.bottom<title->r.top&&chip.left>=p.area.left&&chip.right<=p.area.right);
        if(sourceHover){
            // Render the production path with actual cursor coordinates. The rest of
            // the text row must not become an invisible full-width source button.
            const auto area=p.area;
            const D2D1_POINT_2F on{(chip.left+chip.right)*.5f,(chip.top+chip.bottom)*.5f};
            const D2D1_POINT_2F off{area.right-29.f,on.y};
            CHECK(off.x>chip.right+1.f);
            auto drawAt=[&](D2D1_POINT_2F point,double now){
                rt->Clear(t.bg.D2D());c.NewFrame();Input input{};input.mouse=point;ui.Begin(c,input,.16f,now);
                p.area={14,0,w-14.f,58};cove::Header(p,id);
                c.Line({20,58},{w-20.f,58},t.line,1,false);p.area=area;
                DrawMedia(p);ui.End();
                return ui.Hovered();
            };
            CHECK(drawAt(off,2.2)!=sourceId);
            CHECK(drawAt(on,2.4)==sourceId);
            CHECK(drawAt(on,2.6)==sourceId);
            const auto after=std::find_if(ui.Items().begin(),ui.Items().end(),[&](const auto& item){return item.id==sourceId;});
            CHECK(after!=ui.Items().end()&&std::fabs(Width(after->r)-Width(chip))<.1f&&std::fabs(after->r.left-chip.left)<.1f);
        }
    }
    if(systemActions){
        CHECK(savedTiles==m.tiles);
        CHECK(std::count_if(c.Words().begin(),c.Words().end(),[](const auto& word){return word.text==L"Power";})==1);
        CHECK(std::count_if(c.Words().begin(),c.Words().end(),[](const auto& word){return word.text==L"System actions";})<=1);
        for(int i=0;i<5;++i){
            const auto hit=std::find_if(ui.Items().begin(),ui.Items().end(),[&](const auto& item){return item.id==Ui::Id("tl.pw",i);});
            CHECK(hit!=ui.Items().end()&&!hit->name.empty());
            if(i>=2)CHECK(hit->valueText.starts_with(L"Hold to "));
        }
        if(m.contextualIsland){
            const auto present=[&](uint32_t id){return std::any_of(ui.Items().begin(),ui.Items().end(),[&](const auto& item){return item.id==id;});};
            CHECK(present(Ui::Id("tl.tile",M::kTlNight))&&present(Ui::Id("sys.action.display"))&&present(Ui::Id("sys.action.storage")));
            CHECK(!present(Ui::Id("tl.tile",M::kTlSnip))&&!present(Ui::Id("tl.tile",M::kTlColor)));
        }
        // Verify hold-to-confirm independently without invoking any system power action.
        Ui holdUi;const auto hit=Rect(0,0,80,40);const auto key=Ui::Id("verify.power.hold");
        auto held=[&](Input in,double when,float& progress){
            holdUi.Begin(c,in,.016f,when);
            const bool fired=holdUi.Hold(key,hit,.9f,progress);holdUi.End();return fired;
        };
        float progress=0;Input in{};in.mouse=in.pressPos={20,20};
        CHECK(!held(in,1.,progress));
        in.down=in.pressed=true;CHECK(!held(in,2.,progress));in.pressed=false;
        CHECK(!held(in,2.5,progress)&&progress>0&&progress<1);
        in.mouse={120,20};CHECK(!held(in,2.6,progress)&&progress==0);
        in.mouse={20,20};CHECK(!held(in,2.7,progress)&&progress==0);
        CHECK(held(in,3.7,progress)&&progress==1);
        CHECK(!held(in,4.7,progress));
        in.down=false;in.released=true;CHECK(!held(in,4.8,progress)&&progress==0);
    }
    if(nowMedia){
        const auto title=std::find_if(c.Words().begin(),c.Words().end(),[](const auto& word){return word.text==L"Fixture song with a long title";});
        const auto artist=std::find_if(c.Words().begin(),c.Words().end(),[](const auto& word){return word.text==L"Fixture Artist";});
        CHECK(title!=c.Words().end()&&artist!=c.Words().end()&&title->r.bottom<=artist->r.top);
        for(const char* key:{"ov.prev","ov.play","ov.next"}){
            const auto hit=std::find_if(ui.Items().begin(),ui.Items().end(),[&](const auto& item){return item.id==Ui::Id(key);});
            CHECK(hit!=ui.Items().end()&&hit->r.top>=artist->r.bottom+1.f);
        }
    }
    if(themes){
        int captions=0,details=0;
        for(const auto& word:c.Words()){
            if(word.text.starts_with(L"Preview") || word.text.starts_with(L"Choose a preset") ||
               word.text.ends_with(L"not saved")){
                CHECK(c.Measure(word.text,Weight::Regular,11.5f)<=Width(word.r));
                ++captions;
            }
            if(!word.glyph && std::abs(Height(word.r)-16.f)<.01f && word.r.top>p.area.top+56){
                CHECK(c.Measure(word.text,Weight::Regular,10.5f)<=Width(word.r));
                ++details;
            }
        }
        CHECK(captions==1 && details>0);
    }
    if(id==M::kPgFind&&m.fieldEdit==L"themes")for(int i=0;i<20;++i)CHECK(ids.count(Ui::Id("cv.palette",i))==1);
    if (m.contextualIsland) {
        CHECK(ids.count(Ui::Id("cv.h", 2)) == 1);
        for (int page : M::DefaultPages()) CHECK(ids.count(Ui::Id("cv.nav", page)) == 1);
        CHECK(!ids.count(Ui::Id("cv.nav", M::kPgTools)) && !ids.count(Ui::Id("cv.nav", M::kPgLaunch)) && !ids.count(Ui::Id("cv.nav", M::kPgFind)));
    } else if (m.SlotOf(M::kPgScenes) < 0) CHECK(ids.count(Ui::Id("cv.h", 5)) == 1);
    if(id==M::kPgClassic && m.contextualIsland){
        const auto active=std::find_if(ui.Items().begin(),ui.Items().end(),[](const auto& h){return h.id==Ui::Id("cv.nav",M::kPgClassic);});
        CHECK(active!=ui.Items().end() && active->on);
        if(m.SideNavigation((float)w))CHECK(c.Measure(L"Dashboard",Weight::Medium,9.5f)<=Width(active->r)-8);
        if(m.dashboardEdit) {
            CHECK(!ids.count(Ui::Id("dash.network")) && ids.count(Ui::Id("dash.action",0)) &&
                ids.count(Ui::Id("dash.action",1)) && ids.count(Ui::Id("dash.extra",1)) &&
                ids.count(Ui::Id("dash.extra",2)));
            const uint32_t rail=Ui::Id("dash.edit.scroll")^0x7b8b1d31u;
            if(ids.count(rail)) {
                CHECK(ids.count(Ui::Id("dash.section",0)) && !ids.count(Ui::Id("dash.section",2)));
            } else {
                for(int section=0;section<3;++section)CHECK(ids.count(Ui::Id("dash.section",section)));
            }
        }
        else if(m.dashboardInsights && m.dashboardExtras) {
            CHECK(!ids.count(Ui::Id("dash.network")) && ids.count(Ui::Id("dash.action",30)));
            CHECK(p.dashboardVisible==m.dashboardExtras);
            CHECK(ids.count(Ui::Id("dash.spotlight")) && ids.count(Ui::Id("dash.attention",1)));
            for(const auto& item:ui.Items()) {
                if(item.id!=Ui::Id("dash.spotlight") && item.id!=Ui::Id("dash.attention",1))continue;
                CHECK(!item.name.empty() && item.r.left>=p.area.left && item.r.right<=p.area.right);
                CHECK(item.r.top>=p.area.top && item.r.bottom<=p.area.bottom);
            }
        }
        else {
            CHECK(!ids.count(Ui::Id("dash.action",2))); // no second pause/start control
            CHECK((ids.count(Ui::Id("dash.action",3))!=0)==((m.dashboardMask&2)!=0));
            CHECK(!ids.count(Ui::Id("dash.action",5))&&!ids.count(Ui::Id("dash.action",6))&&!ids.count(Ui::Id("dash.action",7)));
            CHECK((ids.count(Ui::Id("dash.network"))!=0)==((m.dashboardMask&1)!=0));
        }
    }
    if(id==-1&&!m.detailSettings&&m.setQuery.empty()){
        if(m.settingsGroup==3&&m.settingsFeatureBand!=0)CHECK(!ids.count(Ui::Id("cq.button",40))); // no Weather shortcut in Media/Modules
        std::vector<D2D1_RECT_F> settingsControls;
        for(const auto& hit:ui.Items()){
            bool known=false;
            for(int n=0;n<40;++n) known|=hit.id==Ui::Id("cq.toggle",n)||hit.id==Ui::Id("cq.reset",n);
            for(int n:{10,11,12,20,21,22,30,31,32,40,41,60,61,62,70,71})known|=hit.id==Ui::Id("cq.button",n);
            for(int n=100;n<180;++n)known|=hit.id==Ui::Id("cq.button",n);
            if(known)settingsControls.push_back(hit.r);
        }
        for(size_t i=0;i<settingsControls.size();++i)for(size_t j=i+1;j<settingsControls.size();++j){
            auto a=settingsControls[i],b=settingsControls[j];
            CHECK(std::min(a.right,b.right)-std::max(a.left,b.left)<1||std::min(a.bottom,b.bottom)-std::max(a.top,b.top)<1);
        }
    }
    if (id == M::kPgControls) {
        auto volume = std::find_if(ui.Items().begin(), ui.Items().end(), [](const auto& item) { return item.id == Ui::Id("cv.sound"); });
        CHECK(volume != ui.Items().end() && volume->r.top < 145);
    }
    HR(rt->EndDraw());
    CHECK(SaveBitmap(bmp.Get(), pw, ph, L"build\\" + std::to_wstring(w) + L"-" + (variant ? variant : M::PageName(id)) + L".png") == 0);
    printf("Rendered %u page %d, %zu controls\n", w, id, ids.size());
    return 0;
}
// Keep the six tools' targets stable through actual tab selection.
int ToolTabGeometryChecks(M& m){
    const int oldTab=m.toolTab;
    const auto oldField=m.field;const auto oldEdit=m.fieldEdit;
    for(const UINT width:{400u,760u,900u}){
        const UINT height=412;
        ComPtr<IWICBitmap> bmp;
        HR(gfx::Wic()->CreateBitmap(width,height,GUID_WICPixelFormat32bppPBGRA,WICBitmapCacheOnLoad,&bmp));
        ComPtr<ID2D1RenderTarget> rt;
        auto props=D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE,
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM,D2D1_ALPHA_MODE_PREMULTIPLIED));
        HR(gfx::D2D()->CreateWicBitmapRenderTarget(bmp.Get(),props,&rt));
        Canvas c(rt.Get());Ui ui;const Theme t=Theme::From(Seed{});
        m.toolTab=M::kTabTimer;
        D2D1_RECT_F baseline[M::kToolTabs]{};
        for(int tab=0;tab<M::kToolTabs;++tab){
            for(int pass=0;pass<2;++pass){
                rt->BeginDraw();rt->Clear(t.bg.D2D());c.NewFrame();
                ui.Begin(c,Input{},.016f,2.+tab*.1+pass*.016);
                PageCtx p{ui,m,t,t,nullptr,nullptr,1,{18,70,width-18.f,height-18.f}};
                if(pass==0)ui.Fire(Ui::Id("tl.tab",tab));
                DrawTools(p);ui.End();HR(rt->EndDraw());
                CHECK(m.toolTab==tab);
                for(int i=0;i<M::kToolTabs;++i){
                    auto item=std::find_if(ui.Items().begin(),ui.Items().end(),[&](const auto& hit){return hit.id==Ui::Id("tl.tab",i);});
                    CHECK(item!=ui.Items().end());
                    const auto r=item->r;
                    if(tab==0&&pass==0)baseline[i]=r;
                    CHECK(std::fabs(r.left-baseline[i].left)<.1f&&std::fabs(r.right-baseline[i].right)<.1f&&
                          std::fabs(r.top-baseline[i].top)<.1f&&std::fabs(r.bottom-baseline[i].bottom)<.1f);
                    if(pass==1)CHECK(item->on==(i==tab));
                }
            }
            if(width==900&&(tab==M::kTabFocus||tab==M::kTabAlarm)){
                CHECK(SaveBitmap(bmp.Get(),width,height,tab==M::kTabFocus?L"build\\900-ToolsStableFocus.png":L"build\\900-ToolsStableAlarm.png")==0);
            }
        }
    }
    m.toolTab=oldTab;m.field=oldField;m.fieldEdit=oldEdit;
    puts("All six tools retained matching tab geometry in three widths");
    return 0;
}
int DashboardWorkspaceChecks(M& m){
    const auto savedNums=sys::nums;
    const auto savedFaces=m.faceOn;const auto savedSizes=m.faceSize;
    const auto savedInitial=m.initialTab;const auto savedMode=m.dashboardWorkspace;
    const auto savedSide=m.sideNav;const auto savedExtras=m.dashboardExtras;
    const bool savedEdit=m.dashboardEdit,savedInsights=m.dashboardInsights,savedTime=m.dashboardTime;
    m.dashboardEdit=m.dashboardInsights=m.dashboardTime=false;
    m.dashboardExtras=3;m.sideNav=0;m.initialTab=4;
    const int clock=faces::Find("clock.analog");CHECK(clock>=0);
    m.faceOn={clock};m.faceSize.clear();
    for(UINT width:{400u,900u}){
        const UINT h=412;
        ComPtr<IWICBitmap> bmp;HR(gfx::Wic()->CreateBitmap(width,h,GUID_WICPixelFormat32bppPBGRA,WICBitmapCacheOnLoad,&bmp));
        ComPtr<ID2D1RenderTarget> rt;HR(gfx::D2D()->CreateWicBitmapRenderTarget(bmp.Get(),
            D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE,D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM,D2D1_ALPHA_MODE_PREMULTIPLIED)),&rt));
        Ui ui;Canvas c(rt.Get());const auto t=Theme::From(Seed{});
        const int slots=static_cast<int>(m.pages.size());
        auto frame=[&](int page,uint32_t action,int& header,int& dest){
            rt->BeginDraw();rt->Clear(t.bg.D2D());c.NewFrame();ui.Begin(c,Input{},.016f,2.);
            if(action)ui.Fire(action);
            PageCtx p{ui,m,t,t,nullptr,nullptr,1,{14,0,width-14.f,58}};
            header=cove::Header(p,page);p.area={18,70,width-18.f,h-18.f};
            if(page==M::kPgWidgets)DrawWidgetsPage(p);else DrawHome(p);
            dest=p.wantPage;ui.End();return SUCCEEDED(rt->EndDraw());
        };
        auto activeDashboard=[&]{
            auto it=std::find_if(ui.Items().begin(),ui.Items().end(),[](const auto& e){return e.id==Ui::Id("cv.nav",M::kPgClassic);});
            return it!=ui.Items().end()&&it->on;
        };
        m.SetPref(m.dashboardWorkspace,L"CoveDashboardWorkspace",0);
        CHECK(m.OpenPage()==M::kPgClassic&&m.PageAt(m.SlotOf(M::kPgClassic))==M::kPgClassic);
        int header=-1,dest=-1;
        CHECK(frame(M::kPgClassic,Ui::Id("dash.action",90),header,dest));
        CHECK(dest==M::kPgWidgets&&m.dashboardWorkspace==1&&sys::ReadNum(L"CoveDashboardWorkspace",-1)==1);
        CHECK(m.OpenPage()==M::kPgWidgets&&m.PageAt(m.SlotOf(M::kPgClassic))==M::kPgWidgets);
        CHECK(m.SlotOf(M::kPgWidgets)==m.SlotOf(M::kPgClassic)&&static_cast<int>(m.pages.size())==slots);
        CHECK(frame(M::kPgWidgets,Ui::Id("cv.nav",M::kPgClassic),header,dest)&&header==M::kPgWidgets&&activeDashboard());
        CHECK(m.faceOn==std::vector<int>{clock}&&m.faceSize.empty());
        if(width==900)CHECK(SaveBitmap(bmp.Get(),width,h,L"build\\900-DashboardPersonalWorkspace.png")==0);
        CHECK(frame(M::kPgWidgets,Ui::Id("wg.dashboard.overview"),header,dest)&&dest==M::kPgClassic);
        CHECK(m.dashboardWorkspace==0&&m.OpenPage()==M::kPgClassic&&sys::ReadNum(L"CoveDashboardWorkspace",-1)==0);
        CHECK(frame(M::kPgWidgets,Ui::Id("wg.dashboard.default"),header,dest)&&m.dashboardWorkspace==1&&dest==-1);
        CHECK(frame(M::kPgClassic,0,header,dest)&&m.faceOn==std::vector<int>{clock});
        CHECK(m.dashboardWorkspace==1); // render/Find alone does not alter the chosen default
    }
    m.faceOn=savedFaces;m.faceSize=savedSizes;m.dashboardWorkspace=savedMode;m.initialTab=savedInitial;
    m.sideNav=savedSide;m.dashboardExtras=savedExtras;m.dashboardEdit=savedEdit;m.dashboardInsights=savedInsights;m.dashboardTime=savedTime;
    sys::nums=savedNums;++m.pageVisit;
    puts("Dashboard Overview/My widgets routing, shared catalog, continued nav and persistent default passed");
    return 0;
}
// The dashboard workspace scroll rail must never cover the cards, even at
// high DPI or while the last partial row is moving through the viewport.
int WidgetBoardScrollChecks(M& m){
    const auto savedFaces=m.faceOn;
    const auto savedSizes=m.faceSize;
    const int savedPanel=m.facePanel;
    m.facePanel=-1;
    m.faceOn.clear();m.faceSize.clear();
    for(const char* key:{"clock.analog","clock.analogdark","clock.analogmin","clock.digital","clock.daynum","clock.date","prog.day","prog.month"}){
        const int k=faces::Find(key);CHECK(k>=0);
        m.faceOn.push_back(k);m.faceSize[k]=2;
    }
    for(int width:{400,900}){
        constexpr UINT height=412;
        const UINT dpiScale=width==400?100u:150u;
        const UINT px=static_cast<UINT>(width)*dpiScale/100,py=height*dpiScale/100;
        const float dpi=96.f*dpiScale/100;
        ComPtr<IWICBitmap> bmp;HR(gfx::Wic()->CreateBitmap(px,py,GUID_WICPixelFormat32bppPBGRA,WICBitmapCacheOnLoad,&bmp));
        ComPtr<ID2D1RenderTarget> rt;HR(gfx::D2D()->CreateWicBitmapRenderTarget(bmp.Get(),
            D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE,D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM,D2D1_ALPHA_MODE_PREMULTIPLIED),dpi,dpi),&rt));
        Canvas c(rt.Get());Ui ui;ui.Listen(true);Seed seed;seed.look=2;Theme t=Theme::From(seed);
        ++m.pageVisit;double now=2.;
        const uint32_t scroll=Ui::Id("wg.scroll")^0x7b8b1d31u;
        auto frame=[&](Input input=Input{}){
            c.NewFrame();rt->BeginDraw();rt->Clear(t.bg.D2D());ui.Begin(c,input,.016f,now+=.016);
            PageCtx p{ui,m,t,t,nullptr,nullptr,1,{18,70,width-18.f,height-18.f}};
            DrawWidgetsPage(p);ui.End();return SUCCEEDED(rt->EndDraw());
        };
        auto hit=[&](uint32_t id){return std::find_if(ui.Items().begin(),ui.Items().end(),[&](const auto& x){return x.id==id;});};
        auto has=[&](int k){return hit(Ui::Id("wg.card",k))!=ui.Items().end();};
        auto valid=[&](){
            const auto rail=hit(scroll);if(rail==ui.Items().end())return false;
            for(int k:m.faceOn){
                const auto card=hit(Ui::Id("wg.card",k));if(card==ui.Items().end())continue;
                if(card->r.right>rail->r.left-6.9f||card->r.top<106.f||card->r.bottom>height-18.f||
                    Width(card->r)<=0||Height(card->r)<=0)return false;
            }
            return true;
        };
        CHECK(frame());
        CHECK(hit(scroll)!=ui.Items().end());
        const auto rail=hit(scroll)->r;
        Input drag{};drag.down=drag.pressed=true;drag.mouse=drag.pressPos={rail.left+3,rail.bottom-1};
        CHECK(frame(drag));drag.pressed=false;drag.mouse.y=rail.top-2;CHECK(frame(drag));
        drag.down=false;drag.released=true;CHECK(frame(drag));CHECK(frame()&&valid()&&has(m.faceOn.front()));
        CHECK(SaveBitmap(bmp.Get(),px,py,L"build\\"+std::to_wstring(width)+L"-WidgetBoardRailTop.png")==0);
        Input wheel{};wheel.mouse={rail.left-20.f,(rail.top+rail.bottom)/2};wheel.wheel=-2;
        CHECK(frame(wheel));for(int i=0;i<60;++i)CHECK(frame()&&valid());
        drag={};drag.down=drag.pressed=true;drag.mouse=drag.pressPos={rail.left+3,rail.top+1};
        CHECK(frame(drag));drag.pressed=false;drag.mouse.y=rail.bottom+2;CHECK(frame(drag));
        drag.down=false;drag.released=true;CHECK(frame(drag));CHECK(frame()&&valid());
        CHECK(has(m.faceOn.back())&&!has(m.faceOn.front())&&m.facePanel==-1);
        CHECK(SaveBitmap(bmp.Get(),px,py,L"build\\"+std::to_wstring(width)+L"-WidgetBoardRailBottom.png")==0);
    }
    m.faceOn=savedFaces;m.faceSize=savedSizes;m.facePanel=savedPanel;++m.pageVisit;
    puts("Workspace scroll gutter, clipped card hits, wheel and drag passed at 100/150%.");
    return 0;
}
// A shrinking detail panel owns the selected face until the transition
// completes. The board must not paint a second copy underneath it.
int WidgetDetailMorphChecks(M& m){
    const auto savedFaces=m.faceOn;const auto savedSizes=m.faceSize;
    m.CloseFace();
    for(int size:{0,2}){
        const int k=faces::Find(size==0?"list.habits":"list.notes");CHECK(k>=0);
        m.faceOn={k};m.faceSize={{k,size}};++m.pageVisit;
        constexpr UINT w=900,h=412;
        ComPtr<IWICBitmap> bmp;HR(gfx::Wic()->CreateBitmap(w,h,GUID_WICPixelFormat32bppPBGRA,WICBitmapCacheOnLoad,&bmp));
        ComPtr<ID2D1RenderTarget> rt;HR(gfx::D2D()->CreateWicBitmapRenderTarget(bmp.Get(),D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE,
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM,D2D1_ALPHA_MODE_PREMULTIPLIED)),&rt));
        Canvas c(rt.Get());c.Listen(true);Ui ui;ui.Listen(true);Seed seed;seed.look=2;Theme t=Theme::From(seed);double now=2.;
        const std::wstring label=faces::Info(k).name;
        auto frame=[&](uint32_t action=0){
            c.NewFrame();rt->BeginDraw();rt->Clear(t.veil.D2D());ui.Begin(c,Input{},.016f,now+=.016);
            if(action)ui.Fire(action);
            PageCtx pc{ui,m,t,t,nullptr,nullptr,1,{18,70,w-18.f,h-18.f}};DrawWidgetsPage(pc);ui.End();
            return SUCCEEDED(rt->EndDraw());
        };
        auto copies=[&](){return std::count_if(c.Words().begin(),c.Words().end(),[&](const auto& x){return x.text==label;});};
        CHECK(frame()&&copies()==1);
        CHECK(frame(Ui::Id("wg.card",k))&&m.facePanel==k);
        for(int i=0;i<90;++i)CHECK(frame());
        CHECK(frame(Ui::Id("wg.back"))&&m.facePanel==-1);
        bool faceSeen=false;
        for(int i=0;i<100;++i){
            CHECK(frame()&&copies()<=1);
            if(!faceSeen&&copies()==1){faceSeen=true;CHECK(SaveBitmap(bmp.Get(),w,h,L"build\\"+std::to_wstring(size)+L"-WidgetMorphClosing.png")==0);}
        }
        CHECK(faceSeen&&copies()==1);
    }
    m.CloseFace();m.faceOn=savedFaces;m.faceSize=savedSizes;++m.pageVisit;
    puts("Small and large widget detail minimization retained single face ownership.");
    return 0;
}
int WidgetStudioMaterialChecks(M& m){
    const auto savedQuery=m.faceQuery;
    const bool savedSearch=m.faceSearch;
    const float savedW=m.faceAreaW,savedH=m.faceAreaH;
    m.faceQuery.clear();m.faceSearch=false;m.faceAreaW=700;m.faceAreaH=200;
    constexpr UINT w=900,h=760;
    ComPtr<IWICBitmap> bmp;HR(gfx::Wic()->CreateBitmap(w,h,GUID_WICPixelFormat32bppPBGRA,WICBitmapCacheOnLoad,&bmp));
    ComPtr<ID2D1RenderTarget> rt;HR(gfx::D2D()->CreateWicBitmapRenderTarget(bmp.Get(),D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM,D2D1_ALPHA_MODE_PREMULTIPLIED)),&rt));
    const BYTE pixel[4]={180,120,30,255};
    ComPtr<ID2D1Bitmap> blur;HR(rt->CreateBitmap(D2D1::SizeU(1,1),pixel,4,
        D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM,D2D1_ALPHA_MODE_PREMULTIPLIED)),&blur));
    int priorLuma=0;
    for(int tint:{0x242A35,0xEEEFF1}){
        Canvas c(rt.Get());Ui ui;ui.Listen(true);Seed seed;seed.look=2;seed.tint=tint;const Theme t=Theme::From(seed);
        CHECK(t.glass);
        c.NewFrame();rt->BeginDraw();rt->Clear(Color::Rgb(0x787878).D2D());ui.Begin(c,Input{},.016f,2.);
        PageCtx pc{ui,m,t,t,nullptr,nullptr,1,Rect(0,0,w,h)};pc.studioBlur=blur.Get();pc.studioWall=Rect(0,0,w,h);
        DrawWidgetStudio(pc);ui.End();HR(rt->EndDraw());
        WICRect sample{30,550,1,1};BYTE px[4]{};HR(bmp->CopyPixels(&sample,4,4,px));
        const int luma=px[0]+px[1]+px[2];
        if(tint==0x242A35){priorLuma=luma;CHECK(luma<360);}else CHECK(luma>priorLuma+200);
        CHECK(SaveBitmap(bmp.Get(),w,h,tint==0x242A35?L"build\\900-WidgetStudioGlassDark.png":L"build\\900-WidgetStudioGlassLight.png")==0);
    }
    m.faceQuery=savedQuery;m.faceSearch=savedSearch;m.faceAreaW=savedW;m.faceAreaH=savedH;
    puts("Widget studio glass now carries distinct dark and light tint over cached blur.");
    return 0;
}
// Exercise the same collection panel repeatedly with a live Ui, so Tab,
// focus, scroll and activation carry across rendered frames.
int CollectionChecks(M& m,int scale) {
    ShelfEnter(m,true);
    constexpr UINT width=400,height=412;
    const UINT px=width*static_cast<UINT>(scale)/100,py=height*static_cast<UINT>(scale)/100;
    const float dpi=96.f*scale/100;
    ComPtr<IWICBitmap> bmp;
    HR(gfx::Wic()->CreateBitmap(px,py,GUID_WICPixelFormat32bppPBGRA,WICBitmapCacheOnLoad,&bmp));
    ComPtr<ID2D1RenderTarget> rt;
    HR(gfx::D2D()->CreateWicBitmapRenderTarget(bmp.Get(),D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM,D2D1_ALPHA_MODE_PREMULTIPLIED),dpi,dpi),&rt));
    Theme theme=Theme::From(Seed{});
    Canvas canvas(rt.Get());canvas.Listen(true);Ui ui;ui.Listen(true);ui.Keyboard(true);
    double now=2.;
    auto draw=[&](Input input=Input{}){
        canvas.NewFrame();rt->BeginDraw();rt->Clear(theme.bg.D2D());
        ui.Begin(canvas,input,.016f,now+=.016);
        PageCtx page{ui,m,theme,theme,nullptr,nullptr,1,{18,70,width-18.f,height-18.f}};
        DrawShelf(page);
        ui.DrawFocus(theme.accent,theme.bg);
        ui.End();return rt->EndDraw();
    };
    auto find=[&](uint32_t id)->const Ui::Item*{
        for(const auto& item:ui.Items())if(item.id==id)return &item;
        return nullptr;
    };
    auto tabTo=[&](uint32_t id){
        for(size_t i=0;i<ui.Items().size();++i){
            ui.Tab(1);
            if(ui.Focused()==id)return true;
        }
        return false;
    };
    // Actual DirectWrite measures and UI hit targets must agree. The portable
    // layout test covers the breakpoint maths; this checks native controls,
    // keyboard activation and all labels in the narrower panel at each DPI.
    HR(draw());
    CHECK(find(Ui::Id("sh.views",0))&&find(Ui::Id("sh.views",1))&&find(Ui::Id("sh.capture")));
    CHECK(find(Ui::Id("sh.views",0))->name==L"Saved"&&find(Ui::Id("sh.views",1))->name==L"Clipboard");
    const auto* clipboard=find(Ui::Id("sh.views",1));const auto* saved=find(Ui::Id("sh.views",0));
    CHECK(clipboard->on&&!saved->on&&clipboard->r.right<=saved->r.left&&saved->r.right<=find(Ui::Id("sh.capture"))->r.left);
    CHECK(std::abs((clipboard->r.left+saved->r.right)/2.f-width/2.f)<.1f);
    ui.Fire(Ui::Id("sh.views",1));HR(draw());HR(draw());
    CHECK(find(Ui::Id("sh.views",1))->on&&!find(Ui::Id("sh.new"))&&!find(Ui::Id("sh.scope.collection")));
    ui.Fire(Ui::Id("sh.views",0));HR(draw()); // content and accessibility resolve on activation frame
    CHECK(find(Ui::Id("sh.views",0))->on&&!find(Ui::Id("sh.views",1))->on&&!find(Ui::Id("sh.new"))&&find(Ui::Id("sh.scope.collection"))&&!find(Ui::Id("sh.capture")));
    CHECK((ui.IconPhase(Ui::Id("sh.views",0))>=0.f)==!(m.reduceMotion||m.coveMotion==2||m.HighContrast()));
    now+=.25;HR(draw());CHECK(ui.IconPhase(Ui::Id("sh.views",0))<0.f);
    const auto* selectMode=find(Ui::Id("sh.select.mode"));CHECK(selectMode&&selectMode->name==L"Select cards by dragging");
    CHECK(selectMode->r.right<=find(Ui::Id("sh.clear"))->r.left);
    const wchar_t* shelfFilters[]={L"All",L"Text",L"Links",L"Images",L"Files",L"Colors",L"Code"};
    for(int i=0;i<7;++i){
        const auto* chip=find(Ui::Id("sh.filter",i));
        CHECK(chip && chip->name==shelfFilters[i] && chip->role==Ui::Role::Toggle && chip->stop);
        CHECK(Width(chip->r)>=28.f&&Height(chip->r)>=24.f); // icon-only controls, accessible names unchanged
        CHECK(chip->r.left>=18.f && chip->r.right<=width-18.f);
        const auto* scope=find(Ui::Id("sh.scope.collection"));
        CHECK(scope && chip->r.bottom<=scope->r.top);
        for(int j=0;j<i;++j){
            const auto* prior=find(Ui::Id("sh.filter",j));CHECK(prior);
            CHECK(prior->r.right<=chip->r.left || prior->r.bottom<=chip->r.top);
        }
        CHECK(tabTo(Ui::Id("sh.filter",i)));
        ui.FireFocus();HR(draw()); // no second frame needed
        CHECK(find(Ui::Id("sh.filter",i))->on&&shelfui::V().seenFilter==i);
        for(int j=0;j<7;++j)CHECK(find(Ui::Id("sh.filter",j))->on==(j==i));
    }
    CHECK(tabTo(Ui::Id("sh.filter",0)));ui.FireFocus();HR(draw());
    CHECK(find(Ui::Id("sh.filter",0))->on);
    // Actual hover and accelerated nonsequential selection must never replace
    // the card-count text with a category label or retain the old selection.
    auto countWord=[&]()->const Canvas::Word*{
        const auto count=shelfui::V().pinned.size()+shelfui::V().recent.size();
        const auto label=std::to_wstring(count)+(count==1?L" card":L" cards");
        for(const auto& word:canvas.Words())if(word.text==label)return &word;
        return nullptr;
    };
    const auto* initialCount=countWord();CHECK(initialCount);
    const auto countBounds=initialCount->r;
    for(int i:{6,1,5,2,4,3,0}){
        const auto* chip=find(Ui::Id("sh.filter",i));CHECK(chip);
        Input hover{};hover.mouse={(chip->r.left+chip->r.right)/2,(chip->r.top+chip->r.bottom)/2};
        HR(draw(hover));const auto* hoveredCount=countWord();CHECK(hoveredCount);
        CHECK(hoveredCount->r.right==countBounds.right&&hoveredCount->r.top==countBounds.top);
        CHECK(std::none_of(canvas.Words().begin(),canvas.Words().end(),[](const auto& word){return word.text.ends_with(L" filter");}));
        shelfui::V().scroll=570.f;ui.Snap(Ui::Id("sh.scroll"),570.f);
        ui.Fire(Ui::Id("sh.filter",i));HR(draw(hover));const auto* clickedCount=countWord();CHECK(clickedCount);
        CHECK(clickedCount->r.right==countBounds.right&&clickedCount->r.top==countBounds.top&&shelfui::V().scroll==0.f);
        for(int j=0;j<7;++j)CHECK(find(Ui::Id("sh.filter",j))->on==(j==i));
    }
    ui.Fire(Ui::Id("sh.scope.collection"));HR(draw());HR(draw());
    std::set<uint32_t> seen;
    for(size_t pass=0;pass<=m.shelf.Collections().size();++pass){
        CHECK(find(Ui::Id("sh.lib.done")) && !find(Ui::Id("sh.new")) && !find(Ui::Id("sh.filter",0)));
        CHECK(find(Ui::Id("sh.lib.scroll")^0x7b8b1d31u) && !find(Ui::Id("sh.scroll")^0x7b8b1d31u));
        for(const auto& a:ui.Items()){
            CHECK(!a.name.empty() && a.r.left>=18 && a.r.top>=70 && a.r.right<=width-18 && a.r.bottom<=height-18);
            for(const auto& b:ui.Items()){
                if(&a==&b)continue;
                CHECK(a.id!=b.id);
                CHECK(std::min(a.r.right,b.r.right)<=std::max(a.r.left,b.r.left) ||
                      std::min(a.r.bottom,b.r.bottom)<=std::max(a.r.top,b.r.top));
            }
        }
        for(const auto& col:m.shelf.Collections()){
            const int index=static_cast<int>(col.id);
            if(!find(Ui::Id("sh.lib.row",index)))continue;
            seen.insert(col.id);
            for(const auto* action:{"sh.lib.pin","sh.lib.up","sh.lib.down","sh.lib.rename","sh.lib.remove"}){
                const auto id=Ui::Id(action,index);
                const auto* item=find(id);
                CHECK(item && item->name.find(col.name)!=std::wstring::npos);
                CHECK(Height(item->r)>=30 && Width(item->r)>=30 && tabTo(id));
            }
        }
        if(!find(Ui::Id("sh.lib.next")))break;
        CHECK(tabTo(Ui::Id("sh.lib.next")));
        ui.FireFocus();HR(draw());HR(draw());
        CHECK(find(ui.Focused()) && find(ui.Focused())->role==Ui::Role::Toggle);
    }
    CHECK(seen.size()==m.shelf.Collections().size());
    CHECK(tabTo(Ui::Id("sh.lib.prev")));
    ui.FireFocus();HR(draw());HR(draw());
    CHECK(find(Ui::Id("sh.lib.next")));
    CHECK(tabTo(Ui::Id("sh.lib.done")));
    ui.FireFocus();HR(draw());HR(draw());
    CHECK(!find(Ui::Id("sh.new")) && !find(Ui::Id("sh.lib.done")) && find(Ui::Id("sh.scope.collection")));
    printf("Shelf keyboard coverage at %d%%: %zu collections, named actions and isolated scrolling passed\n",scale,seen.size());
    return 0;
}

// Real DrawShelf pointer paths, with synthetic source labels and file references.
// No actual clipboard, external URLs, or user documents are touched.
int ShelfCollectionStackChecks(M& m){
    CHECK(verification::Active()&&m.shelf.Items().empty());
    auto& v=shelfui::V();v=shelfui::View{};ShelfEnter(m,false); // explicit Saved fixture
    const auto work=m.shelf.AddCollection(L"Résumé fixtures");
    const auto dest=m.shelf.AddCollection(L"Video references");
    CHECK(work&&dest);
    std::vector<uint64_t> links;
    const wchar_t* origins[]={L"firefox",L"helium"};
    for(int i=0;i<2;++i){
        CHECK(m.shelf.AddText(L"https://www.youtube.com/watch?v=CoveFixture"+std::to_wstring(i)));
        const auto id=m.shelf.Items().front().id;
        // The owner metadata is synthetic; the pointer/UI move path is real.
        auto* card=const_cast<sys::ShelfItem*>(m.shelf.Find(id));
        CHECK(card&&card->kind==sys::ShelfKind::Link);
        card->sourceApp=origins[i];
        CHECK(m.shelf.AssignCollection(id,work));
        links.push_back(id);
    }
    constexpr UINT width=800,height=520;
    ComPtr<IWICBitmap> bmp;
    HR(gfx::Wic()->CreateBitmap(width,height,GUID_WICPixelFormat32bppPBGRA,WICBitmapCacheOnLoad,&bmp));
    ComPtr<ID2D1RenderTarget> rt;
    HR(gfx::D2D()->CreateWicBitmapRenderTarget(bmp.Get(),D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM,D2D1_ALPHA_MODE_PREMULTIPLIED),96.f,96.f),&rt));
    Canvas c(rt.Get());Theme t=Theme::From(Seed{});Ui ui;ui.Listen(true);
    float currentWidth=static_cast<float>(width),currentHeight=static_cast<float>(height);double now=10.;
    auto frame=[&](Input input=Input{}){
        rt->BeginDraw();rt->Clear(t.bg.D2D());
        ui.Begin(c,input,.016f,now+=.016);
        PageCtx page{ui,m,t,t,nullptr,nullptr,1,{18,70,currentWidth-18.f,currentHeight-18.f}};
        DrawShelf(page);ui.End();return SUCCEEDED(rt->EndDraw());
    };
    auto find=[&](uint32_t id)->const Ui::Item*{for(const auto& item:ui.Items())if(item.id==id)return &item;return nullptr;};
    auto point=[](const D2D1_RECT_F& r){return D2D1_POINT_2F{(r.left+r.right)*.5f,(r.top+r.bottom)*.5f};};
    auto click=[&](uint32_t id){
        const auto* item=find(id);if(!item)return false;
        Input in{};in.down=in.pressed=true;in.mouse=in.pressPos=point(item->r);
        if(!frame(in))return false;
        in.down=in.pressed=false;in.released=true;
        return frame(in)&&frame();
    };
    auto cardId=[](uint64_t id){return Ui::Id("sh.card",static_cast<int>(id));};
    for(float w:{400.f,800.f}){
        currentWidth=w;CHECK(frame());
        const auto* source=find(Ui::Id("sh.scope.source"));CHECK(source);
        const auto* search=find(Ui::Id("sh.search"));CHECK(search);
        CHECK(Width(source->r)<=c.Measure(L"All apps  ▾",Weight::Medium,12)+21.f);
        CHECK(Width(source->r)<Width(search->r));
    }
    currentWidth=static_cast<float>(width);
    for(size_t i=0;i<links.size();++i){
        const auto id=links[i];
        v.collection=work;v.sourceFilter=origins[i];v.filter=static_cast<int>(sys::ShelfKind::Link)+1;
        m.shelfQuery=L"CoveFixture"+std::to_wstring(i);
        CHECK(frame());
        const auto* visible=find(cardId(id));CHECK(visible);
        const auto* open=find(Ui::Id("sh.open",static_cast<int>(id)));const auto* remove=find(Ui::Id("sh.x",static_cast<int>(id)));
        CHECK(open&&remove&&open->name==L"Preview card"&&remove->name==L"Remove card"&&remove->r.right<=open->r.left&&open->r.bottom<=visible->r.bottom);
        CHECK(click(open->id)&&v.preview==id);CHECK(click(Ui::Id("sh.pv.close"))&&!v.preview);visible=find(cardId(id));CHECK(visible);
        Input right{};right.rclick=true;right.mouse=point(visible->r);
        CHECK(frame(right)&&frame());
        CHECK(click(Ui::Id("sh.menu.row",1))&&v.libraryPanel==2&&v.moveCard==id);
        CHECK(click(Ui::Id("sh.lib.row",static_cast<int>(dest))));
        CHECK(v.libraryPanel==0&&v.collection==dest&&v.sourceFilter.empty()&&v.filter==0&&m.shelfQuery.empty());
        CHECK(m.shelf.Find(id)&&m.shelf.Find(id)->collection==dest&&v.focusCard==id&&find(cardId(id)));
        CHECK(v.toast.find(L"Moved to")!=std::wstring::npos);
    }
    // A real pointer rectangle can gather cards without touching the clipboard,
    // then Deselect or explicitly Pin. A cancellation preserves existing data.
    v.collection=dest;v.sourceFilter.clear();v.filter=static_cast<int>(sys::ShelfKind::Link)+1;m.shelfQuery.clear();
    CHECK(frame()&&frame());
    auto rectangle=[&](D2D1_POINT_2F from,D2D1_POINT_2F to,bool cancel){
        Input input{};input.mouse=input.pressPos=from;input.pressed=input.down=true;
        if(!frame(input)||(!v.marquee.active&&!v.stackMarquee.active))return false;
        input.pressed=false;input.mouse=to;if(!frame(input))return false;
        if(cancel){input.rclick=true;if(!frame(input))return false;input.rclick=false;}
        input.down=false;input.released=true;
        return frame(input)&&frame();
    };
    const auto* firstLink=find(cardId(links[0]));const auto* secondLink=find(cardId(links[1]));
    CHECK(firstLink&&secondLink);
    const D2D1_POINT_2F linkFrom{(std::max)(firstLink->r.right,secondLink->r.right)+5,(std::max)(firstLink->r.bottom,secondLink->r.bottom)+4};
    const D2D1_POINT_2F linkTo{(std::min)(firstLink->r.left,secondLink->r.left)+4,(std::min)(firstLink->r.top,secondLink->r.top)+4};
    const auto priorCopy=m.shelfPaste,priorDrag=m.shelfDrag;
    CHECK(rectangle(linkFrom,linkTo,true)&&v.selectedCards.empty()&&!v.marquee.active);
    CHECK(rectangle(linkFrom,linkTo,false)&&v.selectedCards.size()==2&&v.selectedCards.contains(links[0])&&v.selectedCards.contains(links[1]));
    CHECK(m.shelfPaste==priorCopy&&m.shelfDrag==priorDrag&&!v.preview);
    CHECK(find(Ui::Id("sh.selection.pin"))&&find(Ui::Id("sh.selection.clear"))&&!find(Ui::Id("sh.clear")));
    CHECK(click(Ui::Id("sh.selection.clear"))&&v.selectedCards.empty());
    CHECK(rectangle(linkFrom,linkTo,false)&&click(Ui::Id("sh.selection.pin"))&&v.selectedCards.empty());
    CHECK(m.shelf.Find(links[0])->pinned&&m.shelf.Find(links[1])->pinned);
    for(auto id:links)m.shelf.Pin(id,false);
    CHECK(frame());
    // Select mode permits a start on actual content, not just a narrow gutter.
    CHECK(click(Ui::Id("sh.select.mode"))&&v.selectMode);
    firstLink=find(cardId(links[0]));secondLink=find(cardId(links[1]));CHECK(firstLink&&secondLink);
    const D2D1_POINT_2F onCardFrom{(std::min)(firstLink->r.left,secondLink->r.left)+4,(std::min)(firstLink->r.top,secondLink->r.top)+4};
    const D2D1_POINT_2F onCardTo{(std::max)(firstLink->r.right,secondLink->r.right)-4,(std::max)(firstLink->r.bottom,secondLink->r.bottom)-4};
    CHECK(rectangle(onCardFrom,onCardTo,false)&&v.selectedCards.size()==2);
    CHECK(m.shelfPaste==priorCopy&&m.shelfDrag==priorDrag&&!v.preview);
    CHECK(click(Ui::Id("sh.select.mode"))&&!v.selectMode&&v.selectedCards.empty());
    // Sustained stationary edge input scrolls through real native layout and
    // retains cards which leave the viewport; no clipboard or file operation.
    const auto scrollingCollection=m.shelf.AddCollection(L"Scroll fixtures");CHECK(scrollingCollection);
    std::vector<uint64_t> scrollIds;
    for(int i=0;i<30;++i){
        CHECK(m.shelf.AddText(L"Selection scroll fixture "+std::to_wstring(i)));
        auto id=m.shelf.Items().front().id;CHECK(m.shelf.AssignCollection(id,scrollingCollection));scrollIds.push_back(id);
    }
    v.collection=scrollingCollection;v.filter=0;v.sourceFilter.clear();m.shelfQuery.clear();
    CHECK(frame()&&frame()&&click(Ui::Id("sh.select.mode"))&&v.selectMode);
    const auto* newest=find(cardId(scrollIds.back()));CHECK(newest);
    Input edge{};edge.pressed=edge.down=true;edge.mouse=edge.pressPos={newest->r.left+4,newest->r.top+4};
    CHECK(frame(edge)&&v.marquee.active);
    edge.pressed=false;edge.mouse={currentWidth-27,currentHeight-20};
    for(int i=0;i<80;++i)CHECK(frame(edge));
    CHECK(v.scroll>100&&v.selectedCards.contains(scrollIds.back())&&v.selectedCards.contains(scrollIds.front()));
    CHECK(m.shelfPaste==priorCopy&&m.shelfDrag==priorDrag&&!v.preview);
    edge.down=false;edge.released=true;CHECK(frame(edge)&&frame()&&!v.marquee.active);
    CHECK(v.selectedCards.contains(scrollIds.front())&&v.selectedCards.contains(scrollIds.back()));
    CHECK(click(Ui::Id("sh.selection.clear"))&&v.selectedCards.empty());
    CHECK(click(Ui::Id("sh.select.mode"))&&!v.selectMode);
    for(auto id:scrollIds)m.shelf.Remove(id,false);
    CHECK(m.shelf.RemoveCollection(scrollingCollection));
    v.collection=dest;v.filter=static_cast<int>(sys::ShelfKind::Link)+1;CHECK(frame());
    // Simulate a card removed while the move picker is open. The picker
    // remains visible and reports unavailability instead of silently closing.
    CHECK(m.shelf.AddText(L"https://www.youtube.com/watch?v=CoveFixtureRemoved"));
    const auto missing=m.shelf.Items().front().id;
    v.collection=sys::shelfmeta::kAll;v.filter=0;CHECK(frame());
    const auto* removed=find(cardId(missing));CHECK(removed);
    Input goneRight{};goneRight.rclick=true;goneRight.mouse=point(removed->r);
    CHECK(frame(goneRight)&&frame()&&click(Ui::Id("sh.menu.row",1)));
    m.shelf.Remove(missing,false);
    CHECK(frame()&&v.libraryPanel==2&&find(Ui::Id("sh.lib.done")));
    CHECK(!find(Ui::Id("sh.lib.row",static_cast<int>(dest)))&&click(Ui::Id("sh.lib.done")));
    // The virtual collection changes no physical reference files.
    const auto folder=std::filesystem::path(verification::root)/L"shelf-stack-fixture";
    std::filesystem::create_directories(folder);
    std::vector<std::wstring> paths;
    std::vector<uint64_t> files;
    for(int i=0;i<4;++i){
        auto path=folder/(L"Synthetic résumé "+std::to_wstring(i+1)+L".txt");
        {std::ofstream out(path,std::ios::binary);out<<"Synthetic test reference "<<i;CHECK(out.good());}
        paths.push_back(path.wstring());
        CHECK(m.shelf.AddFiles({paths.back()}));
        const auto id=m.shelf.Items().front().id;files.push_back(id);
        CHECK(m.shelf.AssignCollection(id,i==3?dest:work));
    }
    v.collection=sys::shelfmeta::kAll;v.filter=static_cast<int>(sys::ShelfKind::File)+1;
    CHECK(frame());
    auto drag=[&](uint64_t from,uint64_t to){
        const auto* a=find(cardId(from));const auto* b=find(cardId(to));if(!a||!b)return false;
        const auto end=point(b->r);
        Input in{};in.pressed=in.down=true;in.mouse=in.pressPos=point(a->r);
        if(!frame(in))return false;
        in.pressed=false;in.mouse=end;if(!frame(in)||!frame(in))return false;
        in.down=false;in.released=true;return frame(in)&&frame();
    };
    CHECK(drag(files[0],files[3]));
    CHECK(m.shelf.Find(files[0])&&m.shelf.Find(files[3])&&m.shelf.Find(files[3])->collection==dest&&m.shelf.Find(files[3])->files.size()==1);
    v.collection=work;CHECK(frame());
    CHECK(drag(files[0],files[1])&&m.shelf.Find(files[1])->files.size()==2);
    CHECK(drag(files[2],files[1])&&m.shelf.Find(files[1])->files.size()==3);
    CHECK(!m.shelf.Find(files[0])&&!m.shelf.Find(files[2])&&m.shelf.Find(files[1])->collection==work);
    CHECK(m.shelf.UndoStack()&&find(Ui::Id("sh.undo")));
    currentWidth=360.f;currentHeight=360.f;CHECK(frame());const auto* narrow=find(cardId(files[1]));CHECK(narrow);Input menuRight{};menuRight.rclick=true;menuRight.mouse=point(narrow->r);CHECK(frame(menuRight)&&frame());
    const auto* rail=find(Ui::Id("sh.menu.scroll")^0x7b8b1d31u);CHECK(rail);Input wheel{};wheel.mouse=point(rail->r);wheel.wheel=-100;CHECK(frame(wheel));for(int i=0;i<35;++i)CHECK(frame());
    CHECK(v.menuScroll>0);bool sawRemove=false;for(int i=0;i<30;++i)if(const auto* item=find(Ui::Id("sh.menu.row",i))){CHECK(item->r.top>=70&&item->r.bottom<=currentHeight-18);sawRemove|=item->name==L"Remove card";}CHECK(sawRemove);
    v.menu=0;v.menuScroll=0;currentWidth=800.f;currentHeight=520.f;CHECK(frame());
    CHECK(click(cardId(files[1]))&&v.preview==files[1]&&v.picks.size()==3);
    for(int i=0;i<25;++i)CHECK(frame());
    const uint32_t f0=Ui::Id("sh.pv.file",0),f1=Ui::Id("sh.pv.file",1),f2=Ui::Id("sh.pv.file",2);
    CHECK(find(f0)&&find(f1)&&find(f2));
    CHECK(find(f0)->r.top==find(f1)->r.top&&find(f1)->r.top==find(f2)->r.top);
    CHECK(find(f0)->r.right<find(f1)->r.left&&find(f1)->r.right<find(f2)->r.left);
    CHECK(find(f0)->role==Ui::Role::Toggle&&!find(f0)->on&&find(f0)->name.find(L"Synthetic")!=std::wstring::npos);
    CHECK(find(Ui::Id("sh.pv.act",1))&&find(Ui::Id("sh.pv.act",2))); // explicit copy, ungroup
    CHECK(SaveBitmap(bmp.Get(),width,height,L"build\\ShelfStackThreeTiles.png")==0);
    const auto r0=find(f0)->r,r2=find(f2)->r;
    // Start below the file tiles (not on a file); reverse drag picks all three.
    CHECK(rectangle({r2.right-2,r2.bottom+5},{r0.left+2,r0.top+2},false));
    CHECK(v.picks[0]&&v.picks[1]&&v.picks[2]&&!v.stackMarquee.active);
    CHECK(ShelfCancelInteraction()&&frame());
    CHECK(!v.picks[0]&&!v.picks[1]&&!v.picks[2]);
    CHECK(click(Ui::Id("sh.pv.select.mode"))&&v.stackSelectMode);
    const auto inside0=find(f0)->r,inside2=find(f2)->r;
    CHECK(rectangle({inside0.left+4,inside0.top+4},{inside2.right-4,inside2.bottom-4},false));
    CHECK(v.picks[0]&&v.picks[1]&&v.picks[2]&&m.shelfDrag==priorDrag);
    CHECK(SaveBitmap(bmp.Get(),width,height,L"build\\ShelfStackSelection.png")==0);
    CHECK(click(Ui::Id("sh.pv.select.mode"))&&!v.stackSelectMode);
    CHECK(ShelfCancelInteraction()&&frame()&&!v.picks[0]&&!v.picks[1]&&!v.picks[2]);
    CHECK(click(f0)&&v.picks[0]&&find(f0)->on);
    currentWidth=320.f;CHECK(frame());
    CHECK(find(f0)&&find(f1)&&find(f2));
    CHECK(find(f0)->r.top==find(f1)->r.top&&find(f2)->r.top>find(f0)->r.top);
    CHECK(find(f0)->r.right<find(f1)->r.left&&find(f2)->r.right<=currentWidth-18.f);
    currentWidth=800.f;CHECK(frame());CHECK(click(f0)&&!v.picks[0]);
    CHECK(click(Ui::Id("sh.pv.act",2))&&!v.preview);
    size_t originals=0;
    for(const auto& card:m.shelf.Items())for(const auto& file:card.files)
        if(std::find(paths.begin(),paths.end(),file.path)!=paths.end()){++originals;CHECK(!file.owned);}
    CHECK(originals==4&&std::distance(std::filesystem::directory_iterator(folder),std::filesystem::directory_iterator{})==4);
    for(const auto& path:paths)CHECK(std::filesystem::is_regular_file(path));
    CHECK(m.shelf.Find(files[3])&&m.shelf.Find(files[3])->collection==dest);
    while(!m.shelf.Items().empty())m.shelf.Remove(m.shelf.Items().front().id,false);
    CHECK(m.shelf.RemoveCollection(work)&&m.shelf.RemoveCollection(dest));
    m.shelfQuery.clear();v=shelfui::View{};
    puts("Shelf pointer collection moves, cross-collection guard and virtual document tiles passed");
    return 0;
}

// The first Link calendar action must show guidance before touching a
// browser or enabling clipboard listening. Verify actual UI hits at both sizes.
int CalendarGuideChecks(M& m,UINT w,UINT h){
    ComPtr<IWICBitmap> bmp;
    HR(gfx::Wic()->CreateBitmap(w,h,GUID_WICPixelFormat32bppPBGRA,WICBitmapCacheOnLoad,&bmp));
    ComPtr<ID2D1RenderTarget> rt;
    HR(gfx::D2D()->CreateWicBitmapRenderTarget(bmp.Get(),D2D1::RenderTargetProperties(
        D2D1_RENDER_TARGET_TYPE_SOFTWARE,D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM,D2D1_ALPHA_MODE_PREMULTIPLIED),96.f,96.f),&rt));
    Canvas c(rt.Get());Theme t=Theme::From(Seed{});Ui ui;ui.Listen(true);
    const bool fresh=m.calFresh,links=m.calLinks,agenda=m.calAgenda,forecast=m.calForecast,waiting=m.calWaiting;
    m.calFresh=true;m.calLinks=m.calAgenda=m.calForecast=m.calWaiting=false;
    double now=0;
    const auto frame=[&]{
        rt->BeginDraw();rt->Clear(t.bg.D2D());ui.Begin(c,Input{},.016f,now+=.016);
        PageCtx page{ui,m,t,t,nullptr,nullptr,1,{10,10,w-10.f,h-10.f}};
        DrawCalendar(page,1);ui.End();return SUCCEEDED(rt->EndDraw());
    };
    auto find=[&](const char* id)->const Ui::Item*{
        const auto key=Ui::Id(id);
        auto it=std::find_if(ui.Items().begin(),ui.Items().end(),[&](const auto& x){return x.id==key;});
        return it==ui.Items().end()?nullptr:&*it;
    };
    CHECK(frame()&&find("cal.connect"));
    ui.Fire(Ui::Id("cal.connect"));CHECK(frame()&&frame()&&m.calLinks&&!m.calWaiting);
    const auto* google=find("cal.ln.google");const auto* copied=find("cal.ln.any");
    CHECK(google&&copied&&google->name==L"Open Google Calendar settings"&&copied->name==L"Use copied calendar link");
    CHECK(google->r.right<copied->r.left&&google->r.top>=10&&copied->r.bottom<=h-10.f);
    // Simulate the waiting presentation only; don't open a browser or read
    // clipboard data in a hosted test.
    m.calWaiting=true;CHECK(frame()&&find("cal.ln.stop")&&!find("cal.ln.google"));
    m.calFresh=fresh;m.calLinks=links;m.calAgenda=agenda;m.calForecast=forecast;m.calWaiting=waiting;
    return 0;
}

// Detailed preferences have no contextual help-only legacy cards; actual legacy controls
// remain. Exercise the real card placements and scrollbar in both responsive layouts.
int SettingsCardsChecks(M& m){
    const int priorContext=m.contextualIsland;
    const bool priorDetail=m.detailSettings;
    m.detailSettings=true;
    m.setQuery.clear();
    for(int w:{900,400}){
        const int h=w==900?540:680;
        ComPtr<IWICBitmap> bmp;
        HR(gfx::Wic()->CreateBitmap(w,h,GUID_WICPixelFormat32bppPBGRA,WICBitmapCacheOnLoad,&bmp));
        ComPtr<ID2D1RenderTarget> rt;
        HR(gfx::D2D()->CreateWicBitmapRenderTarget(bmp.Get(),D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE,D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM,D2D1_ALPHA_MODE_PREMULTIPLIED),96.f,96.f),&rt));
        Canvas c(rt.Get());Ui ui;Theme t=Theme::From(Seed{});
        std::vector<sheet::BoxSeen> boxes;
        const D2D1_RECT_F area=Rect(10,10,w-20.f,h-20.f);
        auto frame=[&](Input in=Input{}){
            boxes.clear();sheet::boxesSeen=&boxes;c.Listen(true);
            rt->BeginDraw();rt->Clear(t.bg.D2D());ui.Begin(c,in,.016f,2.);
            PageCtx p{ui,m,t,t,nullptr,nullptr,1,area};DrawSettings(p,1);
            sheet::boxesSeen=nullptr;ui.End();return SUCCEEDED(rt->EndDraw());
        };
        auto box=[&](const wchar_t* title)->const sheet::BoxSeen*{
            auto it=std::find_if(boxes.begin(),boxes.end(),[&](const auto& b){return !wcscmp(b.title,title);});
            return it==boxes.end()?nullptr:&*it;
        };
        const uint32_t scrollKey=Ui::Id("set.scroll")^0x7b8b1d31u;
        auto toEdge=[&](bool bottom){
            auto it=std::find_if(ui.Items().begin(),ui.Items().end(),[&](const auto& hit){return hit.id==scrollKey;});
            if(it==ui.Items().end())return false;
            const auto rail=it->r;Input in{};
            in.down=in.pressed=true;in.mouse=in.pressPos={rail.left+3,bottom?rail.bottom-.01f:rail.top+.01f};
            if(!frame(in))return false;
            in.pressed=in.down=false;in.released=true;return frame(in)&&frame();
        };
        auto railClear=[&](){
            const auto rail=std::find_if(ui.Items().begin(),ui.Items().end(),[&](const auto& x){return x.id==scrollKey;});
            if(rail==ui.Items().end())return false;
            for(const auto& card:boxes)if(card.r.right>rail->r.left-6.9f)return false;
            return !boxes.empty();
        };
        m.contextualIsland=1;
        CHECK(frame()&&frame()&&toEdge(false)&&railClear());
        for(auto title:{L"Island",L"Status pill",L"Panel",L"Pages and tiles"})CHECK(!box(title));
        CHECK(box(L"Motion")&&box(L"Notifications")&&box(L"Island layout")&&box(L"Tour"));
        CHECK(!box(L"Layout"));
        CHECK(box(L"Volume and brightness")&&Height(box(L"Volume and brightness")->r)<=58.1f);
        CHECK(box(L"Power")&&(m.portable||Height(box(L"Power")->r)<=42.1f));
        CHECK(std::none_of(ui.Items().begin(),ui.Items().end(),[](const auto& item){
            return item.id==Ui::Id("set.layout",0)||item.id==Ui::Id("set.layout",1);
        }));
        CHECK(std::fabs(box(L"Motion")->r.top-box(L"Notifications")->r.bottom-10)<.1f);
        CHECK(std::fabs(box(L"Island layout")->r.bottom-box(L"Island layout")->r.top-70)<.1f);
        CHECK(std::fabs(box(L"Island layout")->r.top-box(L"Motion")->r.bottom-10)<.1f);
        CHECK(SaveBitmap(bmp.Get(),w,h,L"build\\"+std::to_wstring(w)+L"-PreferencesCompact.png")==0);
        const float modernSpan=box(L"Tour")->r.bottom-box(L"Colour identity")->r.top;
        CHECK(toEdge(true)&&railClear());
        CHECK(box(L"Tour")->r.bottom<=area.bottom-.1f && box(L"Tour")->r.bottom>=area.bottom-26.f);
        CHECK(SaveBitmap(bmp.Get(),w,h,L"build\\"+std::to_wstring(w)+L"-PreferencesCompactEnd.png")==0);
        m.contextualIsland=0;
        CHECK(frame()&&frame()&&toEdge(false)&&railClear());
        for(auto title:{L"Island",L"Status pill",L"Panel",L"Pages and tiles"})CHECK(box(title));
        CHECK(!box(L"Layout")&&Height(box(L"Pages and tiles")->r)<=58.1f);
        CHECK(box(L"Tour")->r.bottom-box(L"Colour identity")->r.top>modernSpan+180.f);
    }
    std::vector<setsearch::Hit> hits;
    for(auto query:{L"island",L"status pill",L"pinning",L"theme",L"pages and tiles"}){
        setsearch::Find(query,hits,true);
        for(const auto& hit:hits)CHECK(!setsearch::At(hit.card).legacyOnly);
        if(!wcscmp(query,L"status pill")||!wcscmp(query,L"pinning"))CHECK(!hits.empty()&&setsearch::At(hits.front().card).group==1);
    }
    for (bool contextual:{false,true}) {
        setsearch::Find(L"volume and brightness",hits,contextual);
        CHECK(!hits.empty()&&!wcscmp(setsearch::At(hits.front().card).title,L"Volume and brightness"));
        setsearch::Find(L"vertical",hits,contextual);
        CHECK(hits.empty());
    }
    setsearch::Find(L"status pill",hits,false);
    CHECK(!hits.empty() && !wcscmp(setsearch::At(hits.front().card).title,L"Status pill"));
    m.contextualIsland=priorContext;m.detailSettings=priorDetail;
    puts("Preferences reflow, separate scroll gutter, range, contextual search and legacy-card retention passed");
    return 0;
}
// Exercise the real shared scrollbar and its bounded native paint path.
int ScrollbarFeedbackChecks(){
    ComPtr<IWICBitmap> bmp;
    HR(gfx::Wic()->CreateBitmap(200,220,GUID_WICPixelFormat32bppPBGRA,WICBitmapCacheOnLoad,&bmp));
    ComPtr<ID2D1RenderTarget> rt;
    HR(gfx::D2D()->CreateWicBitmapRenderTarget(bmp.Get(),D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE,D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM,D2D1_ALPHA_MODE_PREMULTIPLIED),96.f,96.f),&rt));
    Canvas c(rt.Get());Theme t=Theme::From(Seed{});Ui ui;
    struct RestoreContrast { bool was=theme::Contrast(); ~RestoreContrast(){theme::SetContrast(was);} } restoreContrast;
    theme::SetContrast(false);
    const auto view=Rect(10,10,180,200);
    const char* id="test.scroll";
    const uint32_t rail=Ui::Id(id)^0x7b8b1d31u;
    float target=0,shown=0;double now=0;
    auto frame=[&](Input in=Input{},bool calm=false){
        rt->BeginDraw();rt->Clear(t.bg.D2D());
        ui.Begin(c,in,.016f,now+=.016,calm);
        shown=sheet::Scroll(ui,id,target,view,1000.f);
        sheet::Fades(ui,t,id,view,shown,1000.f);
        ui.End();
        return SUCCEEDED(rt->EndDraw());
    };
    CHECK(frame()&&!ui.Busy()&&shown==0);
    const auto getRail=[&](){
        auto it=std::find_if(ui.Items().begin(),ui.Items().end(),[&](const auto& h){return h.id==rail;});
        return it==ui.Items().end()?D2D1_RECT_F{}:it->r;
    };
    const auto hit=getRail();
    CHECK(Width(hit)==9.f&&Height(hit)==190.f);
    Input hover{};hover.mouse={hit.right-4,hit.top+8};
    CHECK(frame(hover)&&ui.Busy());
    for(int i=0;i<25;++i)CHECK(frame(hover));
    CHECK(!ui.Busy()&&getRail().left==hit.left);
    CHECK(frame()&&ui.Busy());
    for(int i=0;i<30;++i)CHECK(frame());
    CHECK(!ui.Busy());
    Input drag=hover;drag.pressed=drag.down=true;drag.pressPos=drag.mouse;
    CHECK(frame(drag)&&target==0); // grabbing the thumb doesn't jump the content
    drag.pressed=false;drag.mouse.y=hit.bottom+10;
    CHECK(frame(drag)&&target==800.f);
    drag.down=false;drag.released=true;
    CHECK(frame(drag)&&target==800.f);
    CHECK(frame(hover,true)); // reduced motion changes instantly, without an easing wake
    for(int i=0;i<15;++i)CHECK(frame(hover,true));
    CHECK(!ui.Busy());
    CHECK(frame(Input{},true)&&!ui.Busy()&&getRail().left==hit.left);
    puts("Scrollbar stable thumb grip, hover settlement and reduced motion");
    return 0;
}
// The scroll affordance is visible only when the mixer really overflows.
int MixerScrollChecks(M& m){
    ComPtr<IWICBitmap> bmp;
    HR(gfx::Wic()->CreateBitmap(320,412,GUID_WICPixelFormat32bppPBGRA,WICBitmapCacheOnLoad,&bmp));
    ComPtr<ID2D1RenderTarget> rt;
    HR(gfx::D2D()->CreateWicBitmapRenderTarget(bmp.Get(),D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE,D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM,D2D1_ALPHA_MODE_PREMULTIPLIED),96.f,96.f),&rt));
    Canvas c(rt.Get());Theme t=Theme::From(Seed{});Ui ui;
    const int previousEdit=m.deskEdit;m.deskEdit=-1;
    auto frame=[&](uint32_t action,Input in=Input{}){
        rt->BeginDraw();rt->Clear(t.bg.D2D());
        ui.Begin(c,in,.016f,2.);
        if(action)ui.Fire(action);
        PageCtx p{ui,m,t,t,nullptr,nullptr,1,{10,10,310,402}};
        DrawMixer(p,1);
        ui.End();
        return SUCCEEDED(rt->EndDraw());
    };
    auto has=[&](uint32_t id){return std::any_of(ui.Items().begin(),ui.Items().end(),[&](const auto& h){return h.id==id;});};
    const auto before=Ui::Id("mix.scroll.back"),after=Ui::Id("mix.scroll.next");
    CHECK(frame(0)&&has(after));
    CHECK(frame(after));CHECK(frame(0)&&has(before));
    CHECK(frame(before));CHECK(frame(0)&&has(after));
    const uint32_t scrollThumb=Ui::Id("mix.scroll.thumb");
    CHECK(has(scrollThumb));
    auto thumb=std::find_if(ui.Items().begin(),ui.Items().end(),[&](const auto& item){return item.id==scrollThumb;});
    CHECK(thumb!=ui.Items().end());
    const auto rail=thumb->r;
    Input drag{};drag.down=drag.pressed=true;drag.mouse=drag.pressPos={rail.left+2,(rail.top+rail.bottom)/2};
    CHECK(frame(0,drag));
    drag.pressed=false;drag.mouse.x=rail.right-1;CHECK(frame(0,drag));
    drag.down=false;drag.released=true;CHECK(frame(0,drag));
    CHECK(frame(0)&&has(before)&&!has(after));
    CHECK(frame(before));
    puts("Mixer scrollbar pointer drag reaches the end");
    CHECK(SaveBitmap(bmp.Get(),320,412,L"build\\320-MixerScroll.png")==0);
    m.deskEdit=previousEdit;
    puts("Mixer overflow arrows navigate in both directions");
    return 0;
}
// Exercise the actual Dashboard controls, not merely their rendered fixture.
// Only the synthetic verification profile is ever used by this fixture.
int DailyStorageChecks() {
    CHECK(verification::Active());
    const auto dir=std::filesystem::path(verification::root)/L"Cove";
    const auto file=dir/L"screentime-daily.v1";
    const auto temp=dir/L"screentime-daily.v1.tmp";
    const auto legacy=dir/L"screentime.txt";
    const int today=activity::Civil(2026,12,25);
    activity::DailyFile store,competitor;
    activity::Ledger record,other;
    CHECK(!store.Start(false,today,record) && !record.enabled);
    { std::ofstream marker(legacy);marker<<"legacy";CHECK(marker.good()); }
    CHECK(store.Start(true,today,record));
    CHECK(!competitor.Start(true,today,other));
    record.days[today][L"synthetic"]=12000;
    CHECK(store.Commit(record));
    printf("Screen Time synthetic commit: %llu ms\n",static_cast<unsigned long long>(store.LastCommitMs()));
    // A successful committed file is ciphertext, not the known app basename.
    {std::ifstream blob(file,std::ios::binary);CHECK(blob.good());
     std::string bytes((std::istreambuf_iterator<char>(blob)),std::istreambuf_iterator<char>());
     CHECK(!bytes.empty()&&bytes.find("CoveDaily1")==std::string::npos);}
    store.Close();
    CHECK(!store.Start(true,today,other));
    { std::ofstream orphan(temp);orphan<<"incomplete";CHECK(orphan.good()); }
    CHECK(store.Start(false,today,other) && other.days==record.days && !std::filesystem::exists(temp));
    // Deny delete sharing on the target. Reading succeeds but replacement fails.
    HANDLE held=CreateFileW(file.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,0,nullptr);
    CHECK(held!=INVALID_HANDLE_VALUE);
    other.days[today][L"synthetic"]=34000;
    const bool replaced=store.Commit(other);
    CloseHandle(held);
    CHECK(!replaced && !std::filesystem::exists(temp));
    store.Close();
    CHECK(store.Start(false,today,other) && other.days==record.days);
    store.Close();
    CHECK(store.Start(false,today+7,other) && other.days.empty());
    store.Close();
    { std::ofstream damaged(file,std::ios::binary|std::ios::trunc);damaged<<"broken";CHECK(damaged.good()); }
    activity::Ledger off;
    CHECK(!store.Start(false,today,off) && !off.enabled);
    CHECK(!store.Start(true,today,off) && std::filesystem::file_size(file)==6);
    CHECK(store.Clear() && !std::filesystem::exists(file));
    CHECK(!store.Start(false,today,off) && !off.enabled);
    CHECK(std::filesystem::file_size(legacy)==6);
    // All artifacts below are synthetic and inside the verification root.
    const auto markerPath=dir/L"daily-no-follow-test.txt";
    {std::ofstream marker(markerPath);marker<<"untouched";CHECK(marker.good());}
    CHECK(CreateHardLinkW(file.c_str(),markerPath.c_str(),nullptr));
    CHECK(!store.Start(false,today,off)&&!store.Start(true,today,off)&&!store.Clear());
    CHECK(std::filesystem::file_size(markerPath)==9&&std::filesystem::file_size(file)==9);
    CHECK(DeleteFileW(file.c_str())); // test-only cleanup of synthetic hard link
    // Windows developer-mode/privilege may not allow symlinks in CI. Report
    // explicitly if creation is unavailable; never pretend that test passed.
    if(CreateSymbolicLinkW(file.c_str(),markerPath.c_str(),0x2)){
        CHECK(!store.Start(false,today,off)&&!store.Start(true,today,off)&&!store.Clear());
        CHECK(std::filesystem::file_size(markerPath)==9);
        CHECK(DeleteFileW(file.c_str()));
        puts("Screen Time synthetic file reparse refusal: PASS");
    }else printf("Screen Time symlink fixture unavailable: %lu\n",static_cast<unsigned long>(GetLastError()));
    // Startup/clear must also refuse redirected temp and lock entries.
    CHECK(CreateHardLinkW(temp.c_str(),markerPath.c_str(),nullptr));
    CHECK(!store.Start(true,today,off)&&!store.Clear()&&!std::filesystem::exists(file));
    CHECK(std::filesystem::file_size(markerPath)==9&&DeleteFileW(temp.c_str()));
    const auto lock=dir/L"screentime-daily.v1.lock";
    CHECK(DeleteFileW(lock.c_str())&&CreateHardLinkW(lock.c_str(),markerPath.c_str(),nullptr));
    CHECK(!store.Start(true,today,off)&&!store.Clear()&&!std::filesystem::exists(file));
    CHECK(std::filesystem::file_size(markerPath)==9&&DeleteFileW(lock.c_str()));
    CHECK(DeleteFileW(markerPath.c_str()));
    return 0;
}

int DashboardClickChecks(M& m) {
    ComPtr<IWICBitmap> bmp;
    HR(gfx::Wic()->CreateBitmap(760,412,GUID_WICPixelFormat32bppPBGRA,WICBitmapCacheOnLoad,&bmp));
    ComPtr<ID2D1RenderTarget> rt;
    HR(gfx::D2D()->CreateWicBitmapRenderTarget(bmp.Get(),D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE,D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM,D2D1_ALPHA_MODE_PREMULTIPLIED),96.f,96.f),&rt));
    Canvas c(rt.Get()); Theme t=Theme::From(Seed{}); Ui ui;
    // Shared renderer on synthetic WIC pixels, with and without motion.
    for(bool calm:{false,true}){
        finish::Cue cue;
        cue.Begin(finish::Kind::Tour,100,false);
        for(uint64_t stamp:{300ull,800ull}){
            const auto phase=cue.Frame(stamp,false,true,100,calm);
            rt->BeginDraw();rt->Clear(D2D1::ColorF(0u,0.f));
            DrawCompletionSparks(c,t.accentHi,50,20,phase);
            HR(rt->EndDraw());
            WICRect region{0,0,100,40};
            BYTE pixels[16000]{};
            HR(bmp->CopyPixels(&region,400,16000,pixels));
            CHECK(std::any_of(std::begin(pixels),std::end(pixels),[](BYTE b){return b!=0;})==(stamp==300));
        }
    }
    const auto previous=sys::nums;
    m.dashboardEdit=false;m.dashboardMask=7;m.dashboardDetails=127;
    int destination=-1, demand=0;
    CHECK(m.dashboardExtras==0 && !m.dashboardInsights);
    auto frame=[&](uint32_t action) {
        rt->BeginDraw();rt->Clear(t.bg.D2D());
        ui.Begin(c,Input{},.016f,2.);
        if(action)ui.Fire(action);
        PageCtx p{ui,m,t,t,nullptr,nullptr,1,{18,70,742,394}};
        DrawHome(p);
        demand=p.dashboardVisible;
        destination=p.wantPage;
        ui.End();
        return rt->EndDraw();
    };
    HR(frame(0));HR(frame(Ui::Id("dash.action",0)));
    CHECK(m.dashboardEdit && m.studioAsk==M::kStudioNone);
    HR(frame(Ui::Id("dash.action",8)));
    CHECK(m.dashboardEdit && std::none_of(ui.Items().begin(),ui.Items().end(),[](const auto& hit){return hit.id==Ui::Id("dash.action",8); }));
    CHECK(!feeds::ScreenTime().enabled);
    HR(frame(Ui::Id("dash.action",40)));CHECK(m.dashboardTime && !feeds::ScreenTime().enabled);
    HR(frame(Ui::Id("dash.action",42)));CHECK(feeds::ScreenTime().enabled);
    if(feeds::ScreenTime().paused){HR(frame(Ui::Id("dash.action",43)));CHECK(!feeds::ScreenTime().paused);}
    HR(frame(Ui::Id("dash.action",43)));CHECK(feeds::ScreenTime().paused);
    feeds::ScreenCommand(feeds::ScreenAction::Shutdown);
    CHECK(!feeds::ScreenTime().enabled);
    HR(frame(0));CHECK(!feeds::ScreenTime().enabled);
    HR(frame(Ui::Id("dash.action",42)));CHECK(!feeds::ScreenTime().enabled && feeds::ScreenTime().issue);
    HR(frame(Ui::Id("dash.action",46)));CHECK(feeds::ScreenTime().enabled && !feeds::ScreenTime().paused);
    HR(frame(Ui::Id("dash.action",44)));CHECK(m.confirmTimeClear && feeds::ScreenTime().enabled);
    HR(frame(Ui::Id("dash.action",45)));CHECK(!feeds::ScreenTime().enabled && !feeds::ScreenTime().week);
    HR(frame(Ui::Id("dash.action",41)));HR(frame(Ui::Id("dash.action",0)));
    HR(frame(Ui::Id("dash.extra",1)));CHECK(m.dashboardExtras==1 && !demand);
    HR(frame(Ui::Id("dash.extra",2)));CHECK(m.dashboardExtras==3 && !demand);
    CHECK(sys::ReadNum(L"CoveDashboardExtras",0)==3);
    HR(frame(Ui::Id("dash.action",0)));HR(frame(0));CHECK(demand==sys::dashboard::Trends);
    HR(frame(Ui::Id("dash.action",30)));CHECK(m.dashboardInsights && demand==3);
    HR(frame(Ui::Id("dash.spotlight")));CHECK(destination==M::kPgSystem);
    HR(frame(Ui::Id("dash.action",0)));CHECK(m.dashboardEdit);
    // Four charts are part of the regular dashboard, with one configuration location.
    CHECK(std::none_of(ui.Items().begin(),ui.Items().end(),[](const auto& hit){return hit.id==Ui::Id("dash.action",60);}));
    const int saved=m.dashboardTrends;
    HR(frame(Ui::Id("dash.action",122)));
    CHECK(cove::trends::Slot(m.dashboardTrends,2)==cove::trends::Disk);
    HR(frame(Ui::Id("dash.action",0)));HR(frame(0));CHECK(demand==sys::dashboard::Trends&&!m.dashboardInsights);
    for(int i=0;i<4;++i){
        const auto id=cove::trends::Slot(m.dashboardTrends,i)==cove::trends::Network?Ui::Id("dash.network"):Ui::Id("dash.metric",i);
        CHECK(std::any_of(ui.Items().begin(),ui.Items().end(),[&](const auto& hit){return hit.id==id&&hit.r.left>=18.f&&hit.r.right<=742.f&&hit.r.top>=70.f&&hit.r.bottom<=394.f;}));
    }
    HR(frame(Ui::Id("dash.metric",0)));CHECK(m.performanceAction==1&&destination!=M::kPgSystem);
    m.performanceAction=0; // fixture never launches a real manager
    HR(frame(Ui::Id("dash.action",0)));CHECK(m.dashboardEdit);
    HR(frame(Ui::Id("dash.action",124)));CHECK(cove::trends::VisibleCount(m.dashboardDetails)==3);
    HR(frame(Ui::Id("dash.action",0)));HR(frame(0));CHECK(demand==sys::dashboard::Trends);
    CHECK(std::none_of(ui.Items().begin(),ui.Items().end(),[](const auto& hit){return hit.id==Ui::Id("dash.metric",3)||hit.id==Ui::Id("dash.network");}));
    HR(frame(Ui::Id("dash.action",30)));CHECK(m.dashboardInsights&&demand==3);
    HR(frame(Ui::Id("dash.action",0)));CHECK(m.dashboardEdit&&!demand);
    HR(frame(Ui::Id("dash.action",1)));CHECK(!m.dashboardExtras&&!m.dashboardInsights&&m.dashboardTrends==cove::trends::Default);
    m.dashboardTrends=saved;
    HR(frame(Ui::Id("dash.section",0)));CHECK(m.dashboardMask==6);
    HR(frame(Ui::Id("dash.section",1)));CHECK(m.dashboardMask==4);
    HR(frame(Ui::Id("dash.section",2)));CHECK(m.dashboardMask==4); // one useful section must remain
    HR(frame(Ui::Id("dash.action",0)));CHECK(!m.dashboardEdit);
    HR(frame(0));CHECK(std::none_of(ui.Items().begin(),ui.Items().end(),[](const auto& hit){return hit.id==Ui::Id("dash.network");}));
    m.dashboardMask=7;
    m.StopTimer();m.SwReset();m.StartFocus(25,5);m.FocusPause(true);
    HR(frame(Ui::Id("dash.action",3)));
    CHECK(destination==M::kPgTools && m.toolTab==M::kTabFocus && m.focusOn && m.focusPaused);
    HR(frame(Ui::Id("dash.action",4)));CHECK(m.deskEditAsk);m.deskEditAsk=false;
    HR(frame(Ui::Id("dash.action",7)));
    CHECK(destination!=M::kPgFind);
    m.coveMessage.clear();
    m.StopFocus();
    auto mask=m.nowShortcutMask;
    m.nowShortcutMask=15;
    m.StartTimer(47);m.StartFocus(25,5);m.SwToggle();
    auto now=[&](int id) {
        rt->BeginDraw();rt->Clear(t.bg.D2D());
        ui.Begin(c,Input{},.016f,2.);
        ui.Fire(Ui::Id("cv.end",id));
        PageCtx p{ui,m,t,t,nullptr,nullptr,1,{18,70,718,394}};
        cove::Page(p,M::kPgHome);
        ui.End();
        return rt->EndDraw();
    };
    HR(now(0));CHECK(!m.timerOn && m.focusOn && m.swOn);
    CHECK(std::any_of(ui.Items().begin(),ui.Items().end(),[](const auto& item){return item.id==Ui::Id("cv.quick.pin",0); }));
    HR(now(1));CHECK(!m.swOn && !m.swAccum && m.focusOn);
    HR(now(2));CHECK(!m.focusOn);
    m.nowShortcutMask=16;
    for(const auto& choice:{std::pair<uint32_t,M::CapAsk>{Ui::Id("cv.snip.area"),M::kCapShot},
                            std::pair<uint32_t,M::CapAsk>{Ui::Id("cv.snip.screen"),M::kCapScreen}}){
        rt->BeginDraw();rt->Clear(t.bg.D2D());ui.Begin(c,Input{},.016f,2.);
        ui.Fire(choice.first);
        PageCtx p{ui,m,t,t,nullptr,nullptr,1,{18,70,718,394}};
        cove::Page(p,M::kPgHome);ui.End();HR(rt->EndDraw());
        CHECK(m.capAsk==choice.second);
        m.capAsk=M::kCapNone; // synthetic fixture never captures the owner screen
    }
    m.nowShortcutMask=192;
    for(int i:{6,7}){
        rt->BeginDraw();rt->Clear(t.bg.D2D());ui.Begin(c,Input{},.016f,2.);
        ui.Fire(Ui::Id("cv.action",400+i));
        PageCtx p{ui,m,t,t,nullptr,nullptr,1,{18,70,718,394}};
        cove::Page(p,M::kPgHome);ui.End();HR(rt->EndDraw());
        if(i==6){CHECK(p.wantPage==-1&&p.wantCompose==PageCtx::NoCompose&&m.field==M::kFieldTodo);m.field=M::kFieldNone;}
        else CHECK(p.wantPage==-1&&p.wantCompose==PageCtx::NoCompose&&m.nowNotes&&m.shelfField==M::kShelfNote);
    }
    const auto beforeNotes=m.shelf.Items().size();
    m.shelfEdit=L"Synthetic quick-note fixture";
    rt->BeginDraw();ui.Begin(c,Input{},.016f,2.);ui.Fire(Ui::Id("cv.notes.save"));
    PageCtx notePage{ui,m,t,t,nullptr,nullptr,1,{18,70,718,394}};
    cove::Page(notePage,M::kPgHome);ui.End();HR(rt->EndDraw());
    CHECK(m.shelfField==M::kShelfNone&&m.shelf.Items().size()==beforeNotes+1);
    const auto noteId=m.shelf.Items().front().id;
    CHECK(m.shelf.Items().front().QuickNote()&&m.shelf.Items().front().Kept());
    m.nowRemoveNote=noteId;
    for(float noteWidth:{280.f,700.f}){
        c.NewFrame();rt->BeginDraw();ui.Begin(c,Input{},.016f,2.);
        PageCtx confirmPage{ui,m,t,t,nullptr,nullptr,1,{18,70,18.f+noteWidth,394}};
        cove::Page(confirmPage,M::kPgHome);ui.End();HR(rt->EndDraw());
        const auto remove=Ui::Id("cv.notes.remove",static_cast<int>(noteId)),copy=Ui::Id("cv.notes.copy",static_cast<int>(noteId));
        const auto a=std::find_if(ui.Items().begin(),ui.Items().end(),[&](const auto& hit){return hit.id==remove;});
        const auto b=std::find_if(ui.Items().begin(),ui.Items().end(),[&](const auto& hit){return hit.id==copy;});
        CHECK(a!=ui.Items().end()&&b!=ui.Items().end()&&b->r.right<a->r.left);
        CHECK(Width(a->r)-2.f*w::ControlInset(Width(a->r))>=c.Measure(L"Confirm",Weight::Medium,12));
    }
    m.nowRemoveNote=0;
    rt->BeginDraw();ui.Begin(c,Input{},.016f,2.);ui.Fire(Ui::Id("cv.chip",480));
    cove::Page(notePage,M::kPgHome);ui.End();HR(rt->EndDraw());
    CHECK(!m.nowNotes&&m.shelf.Find(noteId));
    m.shelf.Remove(noteId,false);
    const auto oldTodos=m.todos;
    m.todos={{L"Original pending task",false,0},{L"Already finished",true,0},{L"Second pending task",false,0}};
    auto taskFrame=[&](uint32_t action){
        rt->BeginDraw();rt->Clear(t.bg.D2D());ui.Begin(c,Input{},.016f,2.);
        if(action)ui.Fire(action);
        PageCtx p{ui,m,t,t,nullptr,nullptr,1,{18,70,742,394}};
        cove::Page(p,M::kPgHome);ui.End();return rt->EndDraw();
    };
    HR(taskFrame(0));CHECK(std::any_of(ui.Items().begin(),ui.Items().end(),[](const auto& item){return item.id==Ui::Id("cv.agenda.todo",0);}));
    HR(taskFrame(Ui::Id("cv.agenda.todo",0)));CHECK(m.todos[0].done&&!m.todos[2].done);
    HR(taskFrame(0));CHECK(std::none_of(ui.Items().begin(),ui.Items().end(),[](const auto& item){return item.id==Ui::Id("cv.agenda.todo",0);}));
    m.todos=oldTodos;m.SaveTodos();
    // Hovering through the secondary trigger must never activate it, even after one second.
    m.sceneTriggerOpen=false;
    auto sceneFrame=[&](Input in,double now,uint32_t fire){
        rt->BeginDraw();rt->Clear(t.bg.D2D());ui.Begin(c,in,.016f,now);
        if(fire)ui.Fire(fire);
        PageCtx p{ui,m,t,t,nullptr,nullptr,1,{18,70,742,394}};
        cove::Page(p,M::kPgScenes);ui.End();return rt->EndDraw();
    };
    HR(sceneFrame(Input{},3.,0));
    auto trigger=std::find_if(ui.Items().begin(),ui.Items().end(),[](const auto& hit){return hit.id==Ui::Id("sc.trigger");});
    CHECK(trigger!=ui.Items().end());
    Input hover{};hover.mouse={(trigger->r.left+trigger->r.right)*.5f,(trigger->r.top+trigger->r.bottom)*.5f};
    HR(sceneFrame(hover,4.,0));HR(sceneFrame(hover,5.,0));CHECK(!m.sceneTriggerOpen);
    HR(sceneFrame(hover,5.1,Ui::Id("sc.trigger")));CHECK(m.sceneTriggerOpen);
    m.sceneTriggerOpen=false;
    puts("Scene trigger opens only on activation, not sustained hover");
    puts("Now task list reflects completed items and supports inline completion");
    m.nowShortcutMask=mask;
    const int oldTimer=m.nowTimerMins, oldFocus=m.nowFocusMins, oldBreak=m.nowBreakMins;
    m.field=M::kFieldQuickTimer;m.fieldEdit=L"17";m.CommitField();
    CHECK(m.field==M::kFieldNone && m.nowTimerMins==17 && !m.timerOn);
    m.field=M::kFieldQuickFocus;m.fieldEdit=L"181";m.CommitField();
    CHECK(m.field==M::kFieldQuickFocus && m.nowFocusMins==oldFocus);
    m.fieldEdit=L"23";m.CommitField();CHECK(m.field==M::kFieldNone && m.nowFocusMins==23);
    m.field=M::kFieldFocusBreak;m.fieldEdit=L"7";m.CommitField();CHECK(m.field==M::kFieldNone&&m.nowBreakMins==7);
    m.nowTimerMins=oldTimer; m.nowFocusMins=oldFocus;m.nowBreakMins=oldBreak;
    sys::nums=previous;
    puts("Dashboard customization, canonical navigation and independent Now end controls passed");
    return 0;
}

// The compact dashboard editor deliberately scrolls: test actual visible hit
// targets, wheel travel, dragging the existing rail, and the final hidden row.
int DashboardEditorScrollChecks(M& m){
    const auto previous=sys::nums;
    const int oldMask=m.dashboardMask,oldDetails=m.dashboardDetails,oldExtras=m.dashboardExtras;
    const bool oldEdit=m.dashboardEdit;
    constexpr int height=336;
    for(int width:{760,400}){
        ComPtr<IWICBitmap> bmp;HR(gfx::Wic()->CreateBitmap(width,height,GUID_WICPixelFormat32bppPBGRA,WICBitmapCacheOnLoad,&bmp));
        ComPtr<ID2D1RenderTarget> rt;
        HR(gfx::D2D()->CreateWicBitmapRenderTarget(bmp.Get(),D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE,D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM,D2D1_ALPHA_MODE_PREMULTIPLIED),96.f,96.f),&rt));
        Canvas c(rt.Get());Ui ui;ui.Listen(true);Theme t=Theme::From(Seed{});
        m.dashboardEdit=true;m.dashboardMask=7;m.dashboardDetails=127;m.dashboardExtras=0;
        ++m.pageVisit;
        double now=2.;
        auto frame=[&](Input input=Input{},uint32_t fire=0u){
            c.NewFrame();rt->BeginDraw();rt->Clear(t.bg.D2D());ui.Begin(c,input,.016f,now+=.016);
            if(fire)ui.Fire(fire);
            PageCtx p{ui,m,t,t,nullptr,nullptr,1,{18,70,width-18.f,height-18.f}};
            DrawHome(p);ui.End();return SUCCEEDED(rt->EndDraw());
        };
        const uint32_t scroll=Ui::Id("dash.edit.scroll")^0x7b8b1d31u;
        auto has=[&](uint32_t id){return std::any_of(ui.Items().begin(),ui.Items().end(),[&](const auto& hit){return hit.id==id;});};
        auto valid=[&](){
            if(!has(Ui::Id("dash.action",0))||!has(Ui::Id("dash.action",1))||!has(scroll))return false;
            std::set<uint32_t> unique;
            for(const auto& hit:ui.Items()){
                if(!unique.insert(hit.id).second)return false;
                bool row=hit.id==Ui::Id("dash.extra",1)||hit.id==Ui::Id("dash.extra",2);
                for(int i=0;i<3;++i)row|=hit.id==Ui::Id("dash.section",i);
                for(int i=20;i<27;++i)row|=hit.id==Ui::Id("dash.action",i);
                if(row && (hit.r.top<110.f || hit.r.bottom>height-57.f || hit.r.left<18.f || hit.r.right>width-18.f))return false;
            }
            return true;
        };
        CHECK(frame()&&valid());
        CHECK(has(Ui::Id("dash.extra",1))&&has(Ui::Id("dash.extra",2))&&!has(Ui::Id("dash.section",2)));
        const auto rail=std::find_if(ui.Items().begin(),ui.Items().end(),[&](const auto& hit){return hit.id==scroll;})->r;
        CHECK(frame(Input{},Ui::Id("dash.section",2))&&m.dashboardMask==7); // hidden row cannot activate
        Input wheel{};wheel.mouse={rail.left-20.f,(rail.top+rail.bottom)/2};wheel.wheel=-2;
        CHECK(frame(wheel));
        for(int i=0;i<90;++i)CHECK(frame()&&valid());
        CHECK(!has(Ui::Id("dash.extra",1))&&has(Ui::Id("dash.section",1)));
        Input drag{};drag.down=drag.pressed=true;drag.mouse=drag.pressPos={rail.left+3,rail.top+1};
        CHECK(frame(drag));drag.pressed=false;drag.mouse.y=rail.bottom+2.f;CHECK(frame(drag));
        drag.down=false;drag.released=true;CHECK(frame(drag));
        CHECK(frame()&&valid()&&has(Ui::Id("dash.section",1))&&has(Ui::Id("dash.section",2)));
        CHECK(has(Ui::Id("dash.action",25))&&has(Ui::Id("dash.action",26)));
        CHECK(frame(Input{},Ui::Id("dash.section",2))&&m.dashboardMask==3);
        CHECK(frame(Input{},Ui::Id("dash.action",25))&&((m.dashboardDetails&(1<<5))==0));
        CHECK(frame(Input{},Ui::Id("dash.action",1))&&m.dashboardMask==7&&m.dashboardDetails==127&&m.dashboardExtras==0);
        CHECK(frame(Input{},Ui::Id("dash.action",0))&&!m.dashboardEdit);
    }
    m.dashboardMask=oldMask;m.dashboardDetails=oldDetails;m.dashboardExtras=oldExtras;m.dashboardEdit=oldEdit;
    sys::nums=previous;++m.pageVisit;
    puts("Compact dashboard editor wheel, rail drag, clipped-row protection, section/detail actions and reset passed");
    return 0;
}

int NowAgendaChecks(M& m){
    auto oldTodos=m.todos;
    auto priorField=m.field;
    auto priorEdit=m.fieldEdit;
    const int oldMask=m.nowShortcutMask;
    m.nowShortcutMask=64;
    m.nowShortcutEdit=false;
    for(int width:{700,400}){
        const int height=372;
        ComPtr<IWICBitmap> bmp;HR(gfx::Wic()->CreateBitmap(width,height,GUID_WICPixelFormat32bppPBGRA,WICBitmapCacheOnLoad,&bmp));
        ComPtr<ID2D1RenderTarget> rt;
        HR(gfx::D2D()->CreateWicBitmapRenderTarget(bmp.Get(),D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE,D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM,D2D1_ALPHA_MODE_PREMULTIPLIED),96.f,96.f),&rt));
        Canvas c(rt.Get());c.Listen(true);Ui ui;Theme t=Theme::From(Seed{});
        auto frame=[&](uint32_t fire=0,Input input=Input{}){
            c.NewFrame();rt->BeginDraw();rt->Clear(t.bg.D2D());ui.Begin(c,input,.016f,2.);
            if(fire)ui.Fire(fire);
            PageCtx p{ui,m,t,t,nullptr,nullptr,1,{18,70,width-18.f,height-18.f}};
            cove::Page(p,M::kPgHome);ui.End();
            return p.wantPage==-1&&SUCCEEDED(rt->EndDraw());
        };
        auto has=[&](uint32_t id){return std::any_of(ui.Items().begin(),ui.Items().end(),[&](const auto& hit){return hit.id==id;});};
        m.todos.clear();m.field=M::kFieldNone;m.fieldEdit.clear();
        CHECK(frame()&&has(Ui::Id("ls.field",M::kFieldTodo)));
        CHECK(std::any_of(c.Words().begin(),c.Words().end(),[](const auto& word){return word.text==L"No pending tasks";}));
        CHECK(frame(Ui::Id("ls.field",M::kFieldTodo))&&m.field==M::kFieldTodo);
        m.fieldEdit=L"Inline task";
        m.CommitField(); // same Enter handler, no alternate task store
        CHECK(m.todos.size()==1&&m.todos[0].text==L"Inline task");
        CHECK(sys::ReadText(L"Todos").find(L"Inline task")!=std::wstring::npos);
        CHECK(frame()&&has(Ui::Id("cv.agenda.todo",0)));
        CHECK(SaveBitmap(bmp.Get(),width,height,L"build\\"+std::to_wstring(width)+L"-NowSingleTask.png")==0);
        m.field=M::kFieldNone;
        CHECK(frame(Ui::Id("cv.agenda.todo",0))&&m.todos[0].done);
        CHECK(frame()&&!has(Ui::Id("cv.agenda.todo",0)));
        // Representative actual #64 drawer dimensions: three rows, compact
        // heading and composer, and no overlap between Add and task controls.
        m.todos={{L"First task"},{L"Second task"},{L"Third task"}};
        CHECK(frame()&&has(Ui::Id("cv.agenda.todo",0))&&has(Ui::Id("cv.agenda.todo",2)));
        CHECK(std::any_of(c.Words().begin(),c.Words().end(),[](const auto& word){return word.text==L"Tasks · 3";}));
        SYSTEMTIME dateNow{};GetLocalTime(&dateNow);wchar_t dateText[80]{};
        GetDateFormatW(LOCALE_USER_DEFAULT,0,&dateNow,L"ddd, MMM d",dateText,80);
        CHECK(std::any_of(c.Words().begin(),c.Words().end(),[&](const auto& word){return word.text==dateText;}));
        const auto composer=std::find_if(ui.Items().begin(),ui.Items().end(),[](const auto& h){return h.id==Ui::Id("ls.field",M::kFieldTodo);});
        const auto firstTask=std::find_if(ui.Items().begin(),ui.Items().end(),[](const auto& h){return h.id==Ui::Id("cv.agenda.todo",0);});
        CHECK(composer!=ui.Items().end()&&firstTask!=ui.Items().end());
        CHECK(composer->r.bottom+3.f<=firstTask->r.top);
        CHECK(SaveBitmap(bmp.Get(),width,height,L"build\\"+std::to_wstring(width)+L"-NowAgendaThree.png")==0);
        CHECK(frame(Ui::Id("ls.field",M::kFieldTodo))&&m.field==M::kFieldTodo);
        m.fieldEdit=L"Fourth task";CHECK(frame());
        CHECK(has(Ui::Id("cv.agenda.add")));
        CHECK(SaveBitmap(bmp.Get(),width,height,L"build\\"+std::to_wstring(width)+L"-NowAgendaCompose.png")==0);
        CHECK(frame(Ui::Id("cv.agenda.add"))&&m.todos.size()==4&&m.todos.back().text==L"Fourth task");
        m.field=M::kFieldNone;
        m.todos.clear();for(int i=0;i<12;++i)m.todos.push_back({L"Task "+std::to_wstring(i+1)});
        const auto scroll=Ui::Id("cv.agenda.scroll")^0x7b8b1d31u;
        CHECK(frame()&&has(scroll)&&has(Ui::Id("cv.agenda.todo",0)));
        auto rail=std::find_if(ui.Items().begin(),ui.Items().end(),[&](const auto& hit){return hit.id==scroll;})->r;
        Input drag{};drag.down=drag.pressed=true;drag.mouse=drag.pressPos={rail.left+3,rail.top+1};
        CHECK(frame(0,drag));drag.pressed=false;drag.mouse.y=rail.bottom-.01f;
        CHECK(frame(0,drag));drag.down=false;drag.released=true;CHECK(frame(0,drag));
        CHECK(frame()&&has(Ui::Id("cv.agenda.todo",11))&&!has(Ui::Id("cv.agenda.todo",0)));
        CHECK(SaveBitmap(bmp.Get(),width,height,L"build\\"+std::to_wstring(width)+L"-NowScrolledTasks.png")==0);
        // Complete the last visible item after scrolling.
        CHECK(frame(Ui::Id("cv.agenda.todo",11))&&m.todos[11].done);
        m.todos.clear();CHECK(frame());
    }
    m.todos=std::move(oldTodos);m.SaveTodos();m.field=priorField;m.fieldEdit=priorEdit;m.nowShortcutMask=oldMask;
    puts("Now task composer, persisted model, full pending row, scroll drag and completion passed");
    return 0;
}

int LaunchDragChecks(M& m){
    const auto saved=m.launchLinks;
    const auto persisted=sys::ReadText(L"CoveLaunchLinks");
    const int selected=m.launchSelected;
    const float scroll=m.launchScroll;
    const bool managing=m.launchManaging,reveal=m.launchReveal;
    for(int width:{700,400}){
        constexpr int height=690;
        ComPtr<IWICBitmap> bmp;HR(gfx::Wic()->CreateBitmap(width,height,GUID_WICPixelFormat32bppPBGRA,WICBitmapCacheOnLoad,&bmp));
        ComPtr<ID2D1RenderTarget> rt;
        HR(gfx::D2D()->CreateWicBitmapRenderTarget(bmp.Get(),D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE,D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM,D2D1_ALPHA_MODE_PREMULTIPLIED),96.f,96.f),&rt));
        Canvas c(rt.Get());Ui ui;ui.Listen(true);Theme t=Theme::From(Seed{});
        std::wstring opened;bool closed=false;
        auto frame=[&](Input input=Input{}){
            c.NewFrame();rt->BeginDraw();rt->Clear(t.bg.D2D());ui.Begin(c,input,.016f,2.);
            PageCtx p{ui,m,t,t,nullptr,nullptr,1,{18,70,width-18.f,height-18.f}};
            DrawLaunchLinks(p);opened=p.wantWebUri;closed=p.wantClose;ui.End();return SUCCEEDED(rt->EndDraw());
        };
        auto center=[&](int i){
            const auto it=std::find_if(ui.Items().begin(),ui.Items().end(),[&](const auto& h){return h.id==Ui::Id("launch.tile",i);});
            if(it==ui.Items().end())return D2D1_POINT_2F{-1.f,-1.f};
            return D2D1_POINT_2F{(it->r.left+it->r.right)/2,(it->r.top+it->r.bottom)/2};
        };
        // Synthetic partial final row, duplicate display names and different hosts.
        const std::vector<cove::launch::Link> original={{L"A",L"https://a.example/",L"g"},{L"A",L"https://b.example/",L"i"},
            {L"C",L"https://c.example/"},{L"D",L"https://d.example/"},{L"E",L"https://e.example/"}};
        CHECK(m.SaveLaunchLinks(original,1));
        m.launchManaging=true;m.launchScroll=0;m.launchReveal=false;m.launchDrag.Reset();
        CHECK(frame());
        Input in{};in.mouse=in.pressPos=center(0);in.down=in.pressed=true;
        CHECK(in.mouse.x>=0&&frame(in)&&m.launchDrag.Pending()&&!m.launchDrag.moved);
        const auto beforeMoves=sys::shortcutSaveAttempts;
        in.pressed=false;in.mouse=center(2);
        CHECK(frame(in)&&m.launchDrag.moved&&m.launchLinks==original&&opened.empty());
        in.mouse=center(4);in.down=false;in.released=true;
        CHECK(frame(in)&&opened.empty()&&!closed&&!m.launchDrag.Pending()&&m.launchSelected==4);
        const std::vector<cove::launch::Link> after={original[1],original[2],original[3],original[4],original[0]};
        CHECK(m.launchLinks==after&&cove::launch::Decode(sys::ReadText(L"CoveLaunchLinks"))==after&&sys::shortcutSaveAttempts==beforeMoves+1);
        CHECK(frame(in)&&m.launchLinks==after&&sys::shortcutSaveAttempts==beforeMoves+1);
        CHECK(frame());in={};in.mouse=in.pressPos=center(4);in.down=in.pressed=true;
        CHECK(frame(in));in.pressed=false;in.down=false;in.released=true;in.mouse=center(0);
        CHECK(frame(in)&&m.launchLinks==original&&m.launchSelected==0&&opened.empty()); // no intermediate move frame
        CHECK(frame());
        in={};in.mouse=in.pressPos=center(1);in.down=in.pressed=true;CHECK(frame(in));
        in.pressed=false;in.mouse=center(3);CHECK(frame(in)&&m.launchLinks==original);
        const auto canceledAt=sys::shortcutSaveAttempts;
        ui.Forget();CHECK(frame()&&!m.launchDrag.Pending()&&m.launchLinks==original);
        in.down=false;in.released=true;CHECK(frame(in)&&sys::shortcutSaveAttempts==canceledAt);
        CHECK(frame());
        in={};in.mouse=in.pressPos=center(1);in.pressed=in.down=true;CHECK(frame(in));
        in.pressed=in.down=false;in.released=true;in.mouse={-20.f,-20.f};
        CHECK(frame(in)&&m.launchLinks==original&&opened.empty()&&sys::shortcutSaveAttempts==canceledAt);
        CHECK(frame());
        in={};in.mouse=in.pressPos=center(1);in.pressed=in.down=true;CHECK(frame(in));
        in.pressed=in.down=false;in.released=true;in.mouse=center(4);sys::failShortcutSave=true;
        CHECK(frame(in)&&m.launchSaveFailed&&m.launchLinks==original&&m.launchSelected==0);
        sys::failShortcutSave=false;
        CHECK(cove::launch::Decode(sys::ReadText(L"CoveLaunchLinks"))==original&&sys::shortcutSaveAttempts==canceledAt+1);
        CHECK(frame());
        // Ordinary click remains selection, not reordering. Outside Edit mode a
        // press/release on different tiles never opens the wrong web address.
        in={};in.mouse=in.pressPos=center(1);in.pressed=in.down=true;CHECK(frame(in));
        in.pressed=in.down=false;in.released=true;CHECK(frame(in)&&m.launchSelected==1&&opened.empty());
        CHECK(sys::shortcutSaveAttempts==canceledAt+1);
        m.launchManaging=false;CHECK(frame());
        in={};in.mouse=in.pressPos=center(1);in.pressed=in.down=true;CHECK(frame(in));
        in.pressed=in.down=false;in.released=true;in.mouse=center(4);CHECK(frame(in)&&opened.empty()&&!closed&&m.launchLinks==original);
        CHECK(frame());in={};in.mouse=in.pressPos=center(1);in.pressed=in.down=true;
        CHECK(frame(in));in.pressed=in.down=false;in.released=true;
        CHECK(frame(in)&&opened==original[1].url&&closed);
    }
    m.launchLinks=saved;m.launchSelected=selected;m.launchScroll=scroll;m.launchManaging=managing;
    m.launchReveal=reveal;m.launchDrag.Reset();m.launchSaveFailed=false;
    CHECK(sys::TrySaveText(L"CoveLaunchLinks",persisted));
    return 0;
}

int LaunchTextChecks(M& m){
    constexpr int width=700,height=372;
    ComPtr<IWICBitmap> bmp;HR(gfx::Wic()->CreateBitmap(width,height,GUID_WICPixelFormat32bppPBGRA,WICBitmapCacheOnLoad,&bmp));
    ComPtr<ID2D1RenderTarget> rt;
    HR(gfx::D2D()->CreateWicBitmapRenderTarget(bmp.Get(),D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE,D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM,D2D1_ALPHA_MODE_PREMULTIPLIED),96.f,96.f),&rt));
    Canvas c(rt.Get());Ui ui;Theme t=Theme::From(Seed{});
    auto frame=[&](Input input=Input{}){
        c.NewFrame();rt->BeginDraw();rt->Clear(t.bg.D2D());ui.Begin(c,input,.016f,2.);
        PageCtx p{ui,m,t,t,nullptr,nullptr,1,{18,70,width-18.f,height-18.f}};
        DrawLaunchLinks(p);ui.End();return SUCCEEDED(rt->EndDraw())&&p.wantWebUri.empty();
    };
    m.launchEditing=true;m.launchEditIndex=-1;m.launchDraft={L"AlphaBeta",L"https://example.com/"};
    m.field=M::kFieldLinkName;m.fieldEdit=m.launchDraft.name;m.ResetTextEdit();
    CHECK(frame()&&m.textEdit.caret==m.fieldEdit.size());
    auto bounds=[&](int kind){
        const auto id=Ui::Id("launch.field",kind);
        const auto it=std::find_if(ui.Items().begin(),ui.Items().end(),[&](const auto& h){return h.id==id&&h.textEntry;});
        return it==ui.Items().end()?D2D1_RECT_F{}:it->r;
    };
    auto name=bounds(M::kFieldLinkName);CHECK(Width(name)>10);
    Input in{};in.mouse=in.pressPos={name.left+12+c.Measure(L"Alpha",Weight::Regular,13),(name.top+name.bottom)/2};
    in.pressed=in.down=true;CHECK(frame(in)&&m.textEdit.caret==5);
    in.pressed=in.down=false;in.released=true;CHECK(frame(in)&&m.textEdit.caret==5);
    m.textFocusSuspended=true;CHECK(frame()&&m.textFocusSuspended&&m.fieldEdit==L"AlphaBeta");
    auto url=bounds(M::kFieldLinkUrl);CHECK(Width(url)>10);
    in={};in.mouse=in.pressPos={url.left+12+c.Measure(L"https://",Weight::Regular,13),(url.top+url.bottom)/2};
    in.pressed=in.down=true;CHECK(frame(in)&&!m.textFocusSuspended&&m.field==M::kFieldLinkUrl&&m.textEdit.caret==8);
    in.pressed=in.down=false;in.released=true;CHECK(frame(in)&&m.launchDraft.name==L"AlphaBeta");
    m.CancelLaunchEdit();m.ResetTextEdit();return 0;
}

int SnipActionChecks(M& m){
    const auto old=m.capAsk;
    for(int width:{280,400,760}){
        constexpr int height=180;
        ComPtr<IWICBitmap> bmp;HR(gfx::Wic()->CreateBitmap(width,height,GUID_WICPixelFormat32bppPBGRA,WICBitmapCacheOnLoad,&bmp));
        ComPtr<ID2D1RenderTarget> rt;
        HR(gfx::D2D()->CreateWicBitmapRenderTarget(bmp.Get(),D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE,D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM,D2D1_ALPHA_MODE_PREMULTIPLIED),96.f,96.f),&rt));
        Canvas c(rt.Get());c.Listen(true);Ui ui;ui.Listen(true);Theme t=Theme::From(Seed{});
        const auto area=Rect(12,12,width-24.f,126);
        auto frame=[&](Input input=Input{}){
            c.NewFrame();rt->BeginDraw();rt->Clear(t.bg.D2D());ui.Begin(c,input,.016f,2.);
            PageCtx p{ui,m,t,t,nullptr,nullptr,1,area};DrawCaptureActions(p,area);ui.End();return SUCCEEDED(rt->EndDraw());
        };
        CHECK(frame());
        auto hit=[&](const char* id){return std::find_if(ui.Items().begin(),ui.Items().end(),[&](const auto& item){return item.id==Ui::Id(id);});};
        CHECK(hit("cp.shot")!=ui.Items().end()&&hit("cp.screen")!=ui.Items().end()&&hit("cp.shot.folder")!=ui.Items().end());
        CHECK(hit("cp.shot")->name==L"Area"&&hit("cp.screen")->name==L"Screen"&&hit("cp.shot")->r.right<=hit("cp.screen")->r.left);
        CHECK(SaveBitmap(bmp.Get(),width,height,L"build\\"+std::to_wstring(width)+L"-SnipActions.png")==0);
        for(const auto& [id,want]:{std::pair{"cp.shot",M::kCapShot},std::pair{"cp.screen",M::kCapScreen},std::pair{"cp.rec",M::kCapRecord}}){
            m.capAsk=M::kCapNone;ui.Fire(Ui::Id(id));CHECK(frame()&&m.capAsk==want);
        }
    }
    m.capAsk=old;
    puts("Snip action surface: distinct Area, Screen and secondary Record mock routing passed");
    return 0;
}

int FindScrollChecks(M& m){
    const int oldField=m.field,oldResult=m.coveResult;
    const auto oldEdit=m.fieldEdit;
    for(int width:{900,400}){
        constexpr int height=372;
        ComPtr<IWICBitmap> bmp;HR(gfx::Wic()->CreateBitmap(width,height,GUID_WICPixelFormat32bppPBGRA,WICBitmapCacheOnLoad,&bmp));
        ComPtr<ID2D1RenderTarget> rt;
        HR(gfx::D2D()->CreateWicBitmapRenderTarget(bmp.Get(),D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE,D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM,D2D1_ALPHA_MODE_PREMULTIPLIED),96.f,96.f),&rt));
        Canvas c(rt.Get());c.Listen(true);Ui ui;ui.Listen(true);Theme t=Theme::From(Seed{});
        bool requestedFocus=false;
        auto frame=[&](Input input=Input{}){
            c.NewFrame();rt->BeginDraw();rt->Clear(t.bg.D2D());ui.Begin(c,input,.016f,2.);
            PageCtx p{ui,m,t,t,nullptr,nullptr,1,{18,70,width-18.f,height-18.f}};
            cove::Page(p,M::kPgFind);requestedFocus=p.wantFindFocus;ui.End();return SUCCEEDED(rt->EndDraw());
        };
        const uint32_t scroll=Ui::Id("cv.find.scroll")^0x7b8b1d31u;
        auto has=[&](uint32_t id){return std::any_of(ui.Items().begin(),ui.Items().end(),[&](const auto& hit){return hit.id==id;});};
        auto named=[&](const wchar_t* name){return std::any_of(ui.Items().begin(),ui.Items().end(),[&](const auto& hit){return hit.name==name;});};
        m.field=M::kFieldCommand;m.fieldEdit=L"all commands";m.coveResult=0;m.coveFindSelection=-1;
        CHECK(frame()&&has(scroll)&&named(L"Timer")&&!has(Ui::Id("cv.chip",993)));
        // A pinned Find with an inactive field must explicitly re-request
        // keyboard ownership on click without clearing the displayed query.
        m.field=M::kFieldNone;
        CHECK(frame()&&!requestedFocus);
        const auto fieldHit=std::find_if(ui.Items().begin(),ui.Items().end(),[](const auto& hit){return hit.id==Ui::Id("cv.command");});
        CHECK(fieldHit!=ui.Items().end());
        Input fieldClick{};fieldClick.pressed=fieldClick.down=true;
        fieldClick.mouse=fieldClick.pressPos={(fieldHit->r.left+fieldHit->r.right)/2,(fieldHit->r.top+fieldHit->r.bottom)/2};
        CHECK(frame(fieldClick)&&!requestedFocus);
        fieldClick.pressed=fieldClick.down=false;fieldClick.released=true;
        CHECK(frame(fieldClick)&&requestedFocus&&m.field==M::kFieldCommand&&m.fieldEdit==L"all commands");
        CHECK(frame()&&!requestedFocus);

        auto rail=std::find_if(ui.Items().begin(),ui.Items().end(),[&](const auto& hit){return hit.id==scroll;})->r;
        Input wheel{};wheel.mouse={rail.left-20,(rail.top+rail.bottom)/2};wheel.wheel=-2;
        CHECK(frame(wheel)&&m.coveFindScroll>0.f&&m.coveResult>0);
        const float previousScroll=m.coveFindScroll;
        // Wheel from the input/header rather than the results still scrolls
        // the Find list. It must not discard command input.
        wheel.mouse={25,85};wheel.wheel=-2;
        CHECK(frame(wheel)&&m.coveFindScroll>previousScroll&&m.field==M::kFieldCommand&&m.fieldEdit==L"all commands");
        Input drag{};drag.down=drag.pressed=true;drag.mouse=drag.pressPos={rail.left+3,rail.top+1};
        CHECK(frame(drag));drag.pressed=false;drag.mouse.y=rail.bottom-.01f;CHECK(frame(drag));drag.down=false;drag.released=true;CHECK(frame(drag));
        CHECK(frame()&&named(L"Keyboard language")&&!named(L"Timer"));
        CHECK(SaveBitmap(bmp.Get(),width,height,L"build\\"+std::to_wstring(width)+L"-FindScrollEnd.png")==0);
        // Explicit result navigation reveals the selected row.
        m.coveResult=0;CHECK(frame()&&m.coveFindScroll<1.f);
        m.fieldEdit=L"keyboard language";m.coveResult=0;CHECK(frame()&&named(L"Keyboard language")&&!has(scroll));
        m.fieldEdit=L"translate";CHECK(frame()&&!has(scroll));
        CHECK(std::any_of(c.Words().begin(),c.Words().end(),[](const auto& word){return word.text==L"Text translation is not available in Cove.";}));
        // Select a real conditional result, let it disappear before Enter,
        // and verify no action that shifted into its index can execute.
        m.StartTimer(60);m.fieldEdit=L"timer";m.coveResult=0;CHECK(frame());
        auto pauseHit=std::find_if(ui.Items().begin(),ui.Items().end(),[](const auto& hit){return hit.name==L"Pause or resume timer";});
        CHECK(pauseHit!=ui.Items().end());
        auto pauseId=std::find_if(m.coveFindIds.begin(),m.coveFindIds.end(),[&](int cmd){return Ui::Id("cv.action",800+cmd)==pauseHit->id;});
        CHECK(pauseId!=m.coveFindIds.end());
        m.coveResult=static_cast<int>(pauseId-m.coveFindIds.begin());CHECK(frame());
        m.StopTimer();m.covePage=-1;cove::Submit(m);
        CHECK(m.covePage==-1&&m.field==M::kFieldCommand&&m.coveFindUnavailable&&m.coveMessage.find(L"no longer available")!=std::wstring::npos);
        CHECK(frame()&&!named(L"Pause or resume timer"));cove::Submit(m);
        CHECK(m.covePage==-1&&m.coveFindUnavailable);
        m.fieldEdit.clear();m.coveResult=0;CHECK(frame());
    }
    m.field=oldField;m.fieldEdit=oldEdit;m.coveResult=oldResult;m.coveFindSelection=-1;
    puts("Find continuous results, manual scroll, selection reveal and keyboard-language search passed");
    return 0;
}

int AcceptanceRenderChecks(M& m){
    // User's actual wide physical surface uses fractional display scaling.
    for(int dpi:{96,120,144,168,192}){
        constexpr int width=420,height=230;
        const UINT pw=static_cast<UINT>(width*dpi/96),ph=static_cast<UINT>(height*dpi/96);
        ComPtr<IWICBitmap> bmp;HR(gfx::Wic()->CreateBitmap(pw,ph,GUID_WICPixelFormat32bppPBGRA,WICBitmapCacheOnLoad,&bmp));
        ComPtr<ID2D1RenderTarget> rt;
        HR(gfx::D2D()->CreateWicBitmapRenderTarget(bmp.Get(),D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE,
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM,D2D1_ALPHA_MODE_PREMULTIPLIED),static_cast<float>(dpi),static_cast<float>(dpi)),&rt));
        Canvas c(rt.Get());c.Listen(true);Ui ui;Theme t=Theme::From(Seed{});
        const auto old=m.wx;m.wx.valid=true;m.wx.code=0;m.wx.isDay=true;m.wx.tempC=9;
        rt->BeginDraw();rt->Clear(Color::Rgb(0x101010).D2D());
        ui.Begin(c,Input{},.016f,2.);
        PageCtx p{ui,m,t,t,nullptr,nullptr,1,{10,50,410,220}};
        ui.Listen(true);
        cove::Landscape(p,p.area);
        sheet::ScanBtn(ui,t,"fixture.scan",Rect(12,10,112,30),false,true,glyph::Restart,L"Scan",L"Scanning…",false);
        sheet::ScanBtn(ui,t,"fixture.scanning",Rect(135,10,112,30),true,true,glyph::Restart,L"Scan",L"Scanning…",false);
        ui.End();HR(rt->EndDraw());m.wx=old;
        CHECK(std::any_of(c.Words().begin(),c.Words().end(),[](const auto& word){return word.text==L"Open-Meteo";}));
        CHECK(std::any_of(ui.Items().begin(),ui.Items().end(),[](const auto& item){return item.id==Ui::Id("cv.weather.credit")&&item.name.find(L"Open-Meteo")!=std::wstring::npos;}));
        for(const wchar_t* text:{L"Scan",L"Scanning…",L"Open-Meteo"}){
            auto word=std::find_if(c.Words().begin(),c.Words().end(),[&](const auto& item){return item.text==text;});
            CHECK(word!=c.Words().end());
            const float renderedSize=wcscmp(text,L"Open-Meteo")==0?11.f:13.f;
            auto* f=gfx::TextFmt(Weight::Medium,renderedSize,Align::Left);CHECK(f);
            ComPtr<IDWriteTextLayout> layout;
            HR(gfx::DWrite()->CreateTextLayout(text,static_cast<UINT32>(wcslen(text)),f,Width(word->r),Height(word->r),&layout));
            DWRITE_LINE_METRICS line{};UINT32 count=0;
            HR(layout->GetLineMetrics(&line,1,&count));CHECK(count==1&&!line.isTrimmed);
        }
        // Outer corner pixels must remain the clear surface; the fully opaque
        // center of the lower edge must be painted. No false fringe outside.
        const auto pixel=[&](float x,float y){
            WICRect rect{static_cast<INT>(x*dpi/96),static_cast<INT>(y*dpi/96),1,1};
            BYTE bgra[4]{};
            return SUCCEEDED(bmp->CopyPixels(&rect,4,4,bgra))&&bgra[0]==16&&bgra[1]==16&&bgra[2]==16&&bgra[3]==255;
        };
        CHECK(pixel(11,51)&&pixel(409,51)&&pixel(11,219)&&pixel(409,219));
        CHECK(!pixel(210,218));
        if(dpi==168)CHECK(SaveBitmap(bmp.Get(),pw,ph,L"build\\175-AcceptanceCornersScan.png")==0);
    }
    puts("Physical-scale scan text bounds and rounded weather mask passed");
    return 0;
}

int BluetoothOrbitChecks(M& m){
    const auto previous=m.btDevs;
    const int previousVisit=m.pageVisit;
    const int previousReduce=m.reduceMotion,previousMotion=m.coveMotion;
    const bool originalScan=m.btScan;
    m.reduceMotion=0;m.coveMotion=0;m.btScan=false;
    // The wide 13-device map may fit without any scrolling. The dense
    // 40-device compact case must reveal all badges using the same single hub.
    for(const auto& [width,count]:{std::pair{520,4},std::pair{520,13},std::pair{250,13},std::pair{250,40},std::pair{660,11}}){
        m.btDevs.clear();
        for(int i=0;i<count;++i){
            sys::BtDev d{};d.id=L"fixture-bt-"+std::to_wstring(i);
            d.name=L"Device "+std::to_wstring(i+1)+(i==7?L" with a long readable Bluetooth device name":L"");
            d.paired=count==11||i<7;d.on=i<(count==11?1:count==4?2:4);d.battery=d.on?78:-1;
            m.btDevs.push_back(std::move(d));
        }
        const int height=count==11?350:300;
        const int dpi=count==11?168:width==250?192:96;
        const UINT pw=static_cast<UINT>(width*dpi/96),ph=static_cast<UINT>(height*dpi/96);
        ComPtr<IWICBitmap> bmp;HR(gfx::Wic()->CreateBitmap(pw,ph,GUID_WICPixelFormat32bppPBGRA,WICBitmapCacheOnLoad,&bmp));
        ComPtr<ID2D1RenderTarget> rt;
        HR(gfx::D2D()->CreateWicBitmapRenderTarget(bmp.Get(),D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE,D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM,D2D1_ALPHA_MODE_PREMULTIPLIED),static_cast<float>(dpi),static_cast<float>(dpi)),&rt));
        Canvas c(rt.Get());c.Listen(true);Ui ui;ui.Listen(true);Theme t=Theme::From(Seed{});
        std::set<std::wstring> reached,inspected,paired;
        double now=2.;
        auto frame=[&](Input input=Input{}){
            c.NewFrame();rt->BeginDraw();rt->Clear(t.bg.D2D());ui.Begin(c,input,.016f,now+=.016);
            PageCtx p{ui,m,t,t,nullptr,nullptr,1,{10,10,width-10.f,height-10.f}};
            DrawBtOrbit(p,p.area);ui.End();
            if(FAILED(rt->EndDraw()))return false;
            if(std::count_if(c.Words().begin(),c.Words().end(),[](const auto& word){return word.glyph==glyph::Bluetooth;})!=1)return false;
            std::set<uint32_t> unique;
            for(const auto& hit:ui.Items()){
                for(const auto& d:m.btDevs)if(hit.name==d.name)reached.insert(d.id);
                if(!unique.insert(hit.id).second||hit.r.top<9.5f||hit.r.bottom>height-9.5f||hit.r.left<9.5f||hit.r.right>width-9.5f)return false;
            }
            return true;
        };
        auto named=[&](const std::wstring& wanted){return std::any_of(ui.Items().begin(),ui.Items().end(),[&](const auto& hit){return hit.name==wanted;});};
        // The shared detail area exposes a paired device's unpair control only
        // when that device is inspected, not as 7 permanently visible buttons.
        auto inspectVisible=[&](){
            std::vector<std::pair<size_t,D2D1_POINT_2F>> targets;
            for(size_t i=0;i<m.btDevs.size();++i){
                const auto& d=m.btDevs[i];if(inspected.count(d.id))continue;
                const auto hit=std::find_if(ui.Items().begin(),ui.Items().end(),[&](const auto& h){return h.name==d.name;});
                if(hit!=ui.Items().end())targets.push_back({i,{(hit->r.left+hit->r.right)/2,(hit->r.top+hit->r.bottom)/2}});
            }
            for(const auto& [i,point]:targets){
                const auto& d=m.btDevs[i];Input hover{};hover.mouse=point;
                if(!frame(hover))return false;
                const std::wstring action=d.on?L"Disconnect ":d.paired?L"Connect ":L"Pair ";
                if(!named(action+d.name))return false;
                const auto unpairCount=std::count_if(ui.Items().begin(),ui.Items().end(),[](const auto& h){return h.name.starts_with(L"Hold to unpair ");});
                if(unpairCount!=(d.paired?1:0))return false;
                if(d.paired){if(!named(L"Hold to unpair "+d.name))return false;paired.insert(d.id);}
                inspected.insert(d.id);
            }
            return true;
        };
        ++m.pageVisit;
        CHECK(frame());
        if(count==4){
            auto badge=[&](uint32_t id=0){
                auto hit=std::find_if(ui.Items().begin(),ui.Items().end(),[&](const auto& item){
                    return (!id||item.id==id)&&std::any_of(m.btDevs.begin(),m.btDevs.end(),[&](const auto& d){return item.name==d.name;});
                });
                return hit==ui.Items().end()?Ui::Item{}:*hit;
            };
            CHECK(ui.Ambient());
            const auto before=badge();CHECK(before.id!=0);
            for(int i=0;i<45;++i)CHECK(frame()&&ui.Ambient());
            const auto after=badge(before.id);CHECK(after.id!=0);
            CHECK(std::fabs(after.r.left-before.r.left)+std::fabs(after.r.top-before.r.top)>1.f);
            Input hover{};hover.mouse={(after.r.left+after.r.right)*.5f,(after.r.top+after.r.bottom)*.5f};
            for(int i=0;i<22;++i)CHECK(frame(hover));
            CHECK(!ui.Ambient());
            const auto stopped=badge(before.id);CHECK(stopped.id!=0);
            for(int i=0;i<8;++i){CHECK(frame(hover)&&!ui.Ambient());const auto held=badge(before.id);CHECK(held.r.left==stopped.r.left&&held.r.top==stopped.r.top);}
            m.reduceMotion=1;CHECK(frame()&&!ui.Ambient());
            const auto restricted=badge(before.id);CHECK(restricted.r.left==stopped.r.left&&restricted.r.top==stopped.r.top);
            // All four remain discoverable with their stationary phase, even
            // in the accessibility/scroll checks below.
        }
        if(width==520&&count==13){
            auto badges=[&](){
                std::vector<Ui::Item> items;
                for(const auto& hit:ui.Items())
                    if(std::any_of(m.btDevs.begin(),m.btDevs.end(),[&](const auto& d){return hit.name==d.name;}))items.push_back(hit);
                return items;
            };
            auto same=[](const std::vector<Ui::Item>& a,const std::vector<Ui::Item>& b){
                if(a.size()!=b.size())return false;
                for(size_t i=0;i<a.size();++i)
                    if(a[i].id!=b[i].id||a[i].r.left!=b[i].r.left||a[i].r.top!=b[i].r.top||
                       a[i].r.right!=b[i].r.right||a[i].r.bottom!=b[i].r.bottom)return false;
                return true;
            };
            const auto initial=badges();CHECK(!initial.empty());
            for(int i=0;i<12;++i){now+=.08;CHECK(frame()&&ui.Ambient()&&same(initial,badges()));}
            // Hover and keyboard focus never drive or displace idle geometry.
            Input observing{};const auto& hit=initial.front().r;
            observing.mouse={(hit.left+hit.right)*.5f,(hit.top+hit.bottom)*.5f};
            for(int i=0;i<22;++i)CHECK(frame(observing)&&same(initial,badges()));
            CHECK(!ui.Ambient());
            const float orbitTop=32.f;
            const float orbitBottom=290.f-cove::BtDetailHeight(width-20.f)-7.f;
            const auto interior=std::find_if(initial.begin(),initial.end(),[&](const auto& item){
                return item.r.top>=orbitTop+14.f&&item.r.bottom<=orbitBottom-14.f;
            });
            CHECK(interior!=initial.end());
            ui.FocusOn(interior->id);
            CHECK(frame()&&!ui.Ambient()&&same(initial,badges()));
            ui.Unfocus();
            // Actual scan alone requests a slow status frame, keeping all hit rects.
            const bool previousScan=m.btScan;
            m.btScan=true;CHECK(frame()&&ui.Ambient()&&same(initial,badges()));
            m.reduceMotion=1;CHECK(frame()&&!ui.Ambient()&&same(initial,badges()));
            m.reduceMotion=0;m.coveMotion=2;CHECK(frame()&&!ui.Ambient()&&same(initial,badges()));
            m.coveMotion=0;m.btScan=false;CHECK(frame()&&ui.Ambient()&&same(initial,badges()));
            // Simulate a real in-flight operation on an existing visible badge.
            auto pending=std::find_if(m.btDevs.begin(),m.btDevs.end(),[&](const auto& d){return d.name==interior->name;});
            CHECK(pending!=m.btDevs.end());
            pending->want=!pending->on;pending->until=GetTickCount64()+60000;
            CHECK(frame()&&ui.Ambient()&&!named(pending->name));
            auto remaining=initial;
            remaining.erase(std::remove_if(remaining.begin(),remaining.end(),[&](const auto& item){return item.name==pending->name;}),remaining.end());
            CHECK(same(remaining,badges()));
            m.reduceMotion=1;CHECK(frame()&&!ui.Ambient()&&same(remaining,badges()));
            m.reduceMotion=0;pending->until=0;CHECK(frame()&&ui.Ambient()&&same(initial,badges()));
            m.btScan=previousScan;
        }
        const uint32_t railId=Ui::Id("bt.orbit.scroll")^0x7b8b1d31u;
        const auto rail=std::find_if(ui.Items().begin(),ui.Items().end(),[&](const auto& hit){return hit.id==railId;});
        const bool scrolls=rail!=ui.Items().end();
        D2D1_RECT_F rect{};if(scrolls)rect=rail->r;
        if(count==40)CHECK(scrolls);
        if(count==11)CHECK(!scrolls&&reached.size()==11);
        const std::wstring basename=L"build\\"+std::to_wstring(width)+(count==40?L"-Dense":count==4?L"-Motion":L"")+L"-BluetoothOrbit";
        CHECK(SaveBitmap(bmp.Get(),pw,ph,basename+L"Start.png")==0);
        CHECK(inspectVisible());
        if(scrolls){
            // Click/drag the real rail, release, inspect every newly exposed
            // badge. Dense layouts never need duplicate centers or guessed IDs.
            for(int k=0;k<=100;++k){
                const float y=k==100?rect.bottom+2.f:rect.top+(rect.bottom-rect.top)*static_cast<float>(k)/100.f;
                Input drag{};drag.down=drag.pressed=true;drag.mouse=drag.pressPos={rect.left+3,rect.top+1.f};
                CHECK(frame(drag));drag.pressed=false;drag.mouse.y=y;CHECK(frame(drag));drag.down=false;drag.released=true;CHECK(frame(drag));
                CHECK(inspectVisible());
                if(inspected.size()==static_cast<size_t>(count)&&k<100)k=99;
            }
        }
        CHECK(reached.size()==static_cast<size_t>(count)&&inspected.size()==static_cast<size_t>(count)&&paired.size()==static_cast<size_t>(count==11?11:(std::min)(7,count)));
        // Keyboard focus selects the same shared detail independently of hover.
        const auto focus=std::find_if(ui.Items().begin(),ui.Items().end(),[&](const auto& h){return std::any_of(m.btDevs.begin(),m.btDevs.end(),[&](const auto& d){return d.name==h.name;});});
        CHECK(focus!=ui.Items().end());
        const auto device=std::find_if(m.btDevs.begin(),m.btDevs.end(),[&](const auto& d){return d.name==focus->name;});
        CHECK(device!=m.btDevs.end());
        const std::wstring focusAction=device->on?L"Disconnect ":device->paired?L"Connect ":L"Pair ";
        const std::wstring focusName=device->name;
        ui.FocusOn(focus->id);CHECK(frame()&&named(focusAction+focusName));
        CHECK(SaveBitmap(bmp.Get(),pw,ph,basename+L"End.png")==0);
        if(count==4)m.reduceMotion=0;
    }
    m.btDevs=previous;m.pageVisit=previousVisit;m.reduceMotion=previousReduce;m.coveMotion=previousMotion;m.btScan=originalScan;
    puts("Bluetooth Orbit: continuous small-map rotation, eased hover pause, stable dense badge geometry with animated guide, scan and pending status motion, reduced motion, single hub, all 4/13/40 devices, shared hover/focus details, all seven safe unpair controls and dense-scroll rail passed");
    return 0;
}

struct DrawerChecks {
    static int FindLandingChecks(){
        Config cfg;cfg.hideFull=false;cfg.gpuIdleSec=0;
        auto model=std::make_unique<Model>(cfg);auto drawer=std::make_unique<Drawer>(cfg,*model);
        auto& m=*model;auto& d=*drawer;
        d.opened=true;d.page=M::kPgFind;m.field=M::kFieldCommand;
        using HS=cove::find_history::Source;
        for(int width:{900,400,240}){
            constexpr int height=372;
            ComPtr<IWICBitmap> bmp;HR(gfx::Wic()->CreateBitmap(width,height,GUID_WICPixelFormat32bppPBGRA,WICBitmapCacheOnLoad,&bmp));
            ComPtr<ID2D1RenderTarget> rt;
            HR(gfx::D2D()->CreateWicBitmapRenderTarget(bmp.Get(),D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE,D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM,D2D1_ALPHA_MODE_PREMULTIPLIED),96.f,96.f),&rt));
            Canvas c(rt.Get());Ui ui;ui.Listen(true);Theme t=Theme::From(Seed{});
            bool requestedFocus=false;
            auto frame=[&](Input input=Input{}){
                c.NewFrame();rt->BeginDraw();rt->Clear(t.bg.D2D());ui.Begin(c,input,.016f,2.);
                PageCtx p{ui,m,t,t,nullptr,nullptr,1,{18,70,width-18.f,height-18.f}};
                cove::Page(p,M::kPgFind);requestedFocus=p.wantFindFocus;ui.End();return SUCCEEDED(rt->EndDraw());
            };
            auto named=[&](const wchar_t* name){return std::find_if(ui.Items().begin(),ui.Items().end(),[&](const auto& hit){return hit.name==name;});};
            m.coveFindHistory.Clear();m.coveFindHistory.Record(L"stopwatch",L"Stopwatch",HS::Command);
            m.coveFindHistory.Record(L"focus",L"Focus",HS::Command);
            const auto id=m.coveFindHistory.Entries().front().id;
            m.field=M::kFieldCommand;m.fieldEdit.clear();m.coveFindSelection=-1;m.covePage=-1;
            CHECK(frame()&&named(L"Timer")!=ui.Items().end()&&named(L"Settings")!=ui.Items().end());
            const auto commands=std::find_if(ui.Items().begin(),ui.Items().end(),[](const auto& hit){return hit.id==Ui::Id("cv.chip",990);});
            const auto themes=std::find_if(ui.Items().begin(),ui.Items().end(),[](const auto& hit){return hit.id==Ui::Id("cv.chip",991);});
            CHECK(commands!=ui.Items().end()&&themes!=ui.Items().end()&&themes->name==L"Themes");
            CHECK(std::fabs(commands->r.left-18.f)<.1f&&std::fabs(themes->r.right-(width-18.f))<.1f);
            CHECK(commands->r.right+5.9f<=themes->r.left&&std::fabs(commands->r.top-themes->r.top)<.1f);
            CHECK(m.coveFindIds.size()==10); // 5 shortcuts + 2 history + 2 browse + Clear
            const auto first=m.coveFindIds.front();
            CHECK(named(L"Timer")->r.bottom-named(L"Timer")->r.top<=49);
            d.Handle(WM_KEYDOWN,VK_TAB,0);CHECK(m.coveResult==1);
            d.Handle(WM_KEYDOWN,VK_UP,0);CHECK(m.coveResult==0);
            m.coveResult=5;CHECK(frame()); // first recent, scroll/reveal in narrow drawer
            auto item=std::find_if(ui.Items().begin(),ui.Items().end(),[&](const auto& hit){return hit.id==Ui::Id("cv.find.recent",id);});
            CHECK(item!=ui.Items().end());
            Input press{};press.mouse=press.pressPos={(item->r.left+item->r.right)/2,(item->r.top+item->r.bottom)/2};
            press.pressed=press.down=true;CHECK(frame(press)&&m.fieldEdit.empty());
            press.pressed=press.down=false;press.released=true;CHECK(frame(press)&&requestedFocus&&m.fieldEdit==L"focus");
            CHECK(m.covePage==-1&&!m.coveFindLaunch&&m.coveFindReplayPending);
            d.Handle(WM_KEYDOWN,VK_RETURN,0);CHECK(m.covePage==-1&&!m.coveFindLaunch);
            CHECK(frame()&&!m.coveFindReplayPending);
            d.Handle(WM_KEYDOWN,VK_RETURN,0);CHECK(m.covePage==M::kPgTools&&m.toolTab==M::kTabFocus);
            m.field=M::kFieldCommand;m.fieldEdit.clear();m.coveFindSelection=-1;m.covePage=-1;CHECK(frame());
            CHECK(m.coveFindIds.front()==first&&m.coveFindHistory.Entries().size()==2);
            m.coveResult=static_cast<int>(m.coveFindIds.size())-1;CHECK(frame());
            d.Handle(WM_KEYDOWN,VK_RETURN,0);CHECK(m.coveFindHistory.Entries().empty()&&m.covePage==-1);
            CHECK(frame()&&m.coveFindIds.size()==7&&m.fieldEdit.empty());
        }
        d.opened=false;puts("Find landing: responsive shortcuts, keyboard, deliberate replay, clear and session history passed");return 0;
    }
    static int FindKeyboard(Drawer& d){
        auto& m=d.model;
        d.opened=true;d.page=M::kPgFind;m.field=M::kFieldCommand;
        auto key=[&](WPARAM k){d.Handle(WM_KEYDOWN,k,0);};
        auto type=[&](WPARAM k){d.Handle(WM_CHAR,k,0);};
        for(int w:{400,900}){
            m.findEdit={};m.fieldEdit=L"abc";m.coveFindSelection=-1;m.coveResult=0;
            CHECK(Render(m,M::kPgFind,w,372,L"FindText")==0);
            key(VK_LEFT);type('X');CHECK(m.fieldEdit==L"abXc");
            type(VK_BACK);CHECK(m.fieldEdit==L"abc");
            key(VK_DELETE);CHECK(m.fieldEdit==L"ab");
            key(VK_HOME);type('Y');key(VK_END);type('Z');CHECK(m.fieldEdit==L"YabZ");
            type(1);CHECK(m.fieldEdit==L"YabZ"&&m.findEdit.Length()==4);
            type('q');CHECK(m.fieldEdit==L"q");type(VK_BACK);
            for(auto ch:std::wstring(L"all commands"))type(ch);
            CHECK(Render(m,M::kPgFind,w,372,L"FindTextMove")==0);
            key(VK_RIGHT);CHECK(m.coveResult==0);
            key(VK_DOWN);CHECK(m.coveResult==m.coveResultCols);key(VK_UP);CHECK(m.coveResult==0);
            key(VK_TAB);CHECK(m.coveResult==1);
            m.coveResult=16;CHECK(Render(m,M::kPgFind,w,372,L"FindTextScroll")==0);
            const auto scroll=m.coveFindScroll;const auto ids=m.coveFindIds;
            CHECK(scroll>0&&m.coveResult==16);
            key(VK_LEFT);key(VK_LEFT);
            CHECK(Render(m,M::kPgFind,w,372,L"FindTextCaret")==0);
            CHECK(m.coveFindScroll==scroll&&m.coveResult==16&&m.coveFindIds==ids&&m.findEdit.caret==10);
            type(1);CHECK(Render(m,M::kPgFind,w,372,L"FindTextSelected")==0);
            CHECK(m.coveFindScroll==scroll&&m.coveResult==16);
            for(int i=0;i<120;++i)type('w');
            CHECK(Render(m,M::kPgFind,w,372,L"FindTextLong")==0&&m.findEdit.offset>0);
            key(VK_HOME);CHECK(Render(m,M::kPgFind,w,372,L"FindTextHome")==0&&m.findEdit.offset==0);
            type(1);for(auto ch:std::wstring(L"stopwatch"))type(ch);
            CHECK(Render(m,M::kPgFind,w,372,L"FindStopwatch")==0);
            m.covePage=-1;key(VK_RETURN);
            CHECK(m.covePage==M::kPgTools&&m.toolTab==1);
            m.covePage=-1;m.field=M::kFieldCommand;
        }
        d.opened=false;
        puts("Find keyboard: caret, insert/delete, selection, results, scroll, overflow and Enter passed");
        return 0;
    }
    static int RapidTabs(Drawer& d){
        auto& m=d.model;
        constexpr int height=130,width=700;
        ComPtr<IWICBitmap> bmp;HR(gfx::Wic()->CreateBitmap(width,height,GUID_WICPixelFormat32bppPBGRA,WICBitmapCacheOnLoad,&bmp));
        ComPtr<ID2D1RenderTarget> rt;
        HR(gfx::D2D()->CreateWicBitmapRenderTarget(bmp.Get(),D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE,D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM,D2D1_ALPHA_MODE_PREMULTIPLIED),96.f,96.f),&rt));
        Canvas c(rt.Get());auto& ui=d.ui;Theme t=Theme::From(Seed{});
        m.pages={M::kPgHome,M::kPgToday,M::kPgShelf,M::kPgControls,M::kPgClassic,M::kPgScenes};
        m.launchTab=1;
        double now=0;
        for(bool pinned:{false,true})for(int ms:{1,8,16,32,160}){
            d.opened=true;d.pinNow=pinned;m.contextualIsland=!pinned;
            d.page=M::kPgHome;d.input={};m.covePage=-1;
            const auto launch=pinned?Ui::Id("cv.h",6):Ui::Id("cv.nav",M::kPgLinks);
            const uint32_t tabs[]={Ui::Id("cv.nav",M::kPgHome),Ui::Id("cv.nav",M::kPgToday),
                Ui::Id("cv.nav",M::kPgShelf),Ui::Id("cv.h",2),launch};
            const int dests[]={M::kPgHome,M::kPgToday,M::kPgShelf,M::kPgFind,M::kPgLinks};
            auto frame=[&](){
                const float dt=ms*.001f;now+=dt;
                c.NewFrame();rt->BeginDraw();rt->Clear(t.bg.D2D());
                ui.Begin(c,d.BodyInput({0,0}),dt,now);
                PageCtx p{ui,m,t,t,nullptr,nullptr,1,{14,0,width-14.f,58}};
                const int dest=cove::Header(p,d.page);
                d.NavigateHeader(dest);
                ui.End();d.input.pressed=d.input.released=false;
                return SUCCEEDED(rt->EndDraw());
            };
            auto point=[&](uint32_t id){
                for(const auto& h:ui.Items())if(h.id==id)return D2D1_POINT_2F{(h.r.left+h.r.right)/2,(h.r.top+h.r.bottom)/2};
                return D2D1_POINT_2F{-1,-1};
            };
            CHECK(frame());
            int delivered=0;
            for(int i=0;i<5;++i){
                const auto at=point(tabs[i]);CHECK(at.x>=0&&ui.HitAt(at)==tabs[i]);
                d.input.mouse=d.input.pressPos=at;d.input.pressed=d.input.down=true;CHECK(frame());
                CHECK(d.HeaderEngaged());
                d.QueueRelease(at);
                // A queued move between WM_LBUTTONUP and the next 60 Hz paint.
                if(ms<16)d.input.mouse=point(tabs[(i+1)%5]);
                CHECK(frame());
                if(d.page==dests[i])++delivered;
                CHECK(d.opened&&d.page==dests[i]&&d.Pinned()==pinned);
                if(d.page==M::kPgFind){
                    CHECK(d.findFocusRequested&&m.field==M::kFieldCommand);
                    m.fieldEdit=L"settings display";
                    m.indexedFind.Request(m.fieldEdit,d.hwnd,WM_APP_INDEXEDFIND);
                    m.coveFindLaunch.emplace(); // stale launch must be discarded on navigation
                    d.typing=true;d.typingFrom=d.hwnd;
                }else if(i==4){
                    CHECK(d.navFocusRequested&&!d.findFocusRequested&&!d.findDismissPending);
                    CHECK(!m.coveFindLaunch&&!m.indexedFind.Snapshot(L"settings display"));
                    d.SyncTyping();CHECK(!d.typing&&!d.typingFrom);
                    d.needsFrame=false;d.Handle(WM_APP_INDEXEDFIND,0,0);
                    CHECK(!d.needsFrame); // late worker notification cannot reopen Find
                }
                d.navFocusRequested=false;
            }
            printf("header cadence=%d ms, pinned=%d: delivered=%d/5, Launch=%d\n",ms,pinned,delivered,d.page==M::kPgLinks);
            d.keys=true;d.keysFrom=nullptr;
            d.Handle(WM_ACTIVATE,WA_INACTIVE,0);
            CHECK(d.opened==pinned&&!d.keys&&d.page==M::kPgLinks);
        }
        d.opened=false;
        return 0;
    }
    static int FindOffscreen(){
        // Exercise the actual dispatcher and header without foreground focus,
        // cursor movement, a real clipboard, or opening any result.
        Config cfg;cfg.hideFull=false;cfg.gpuIdleSec=0;
        auto m=std::make_unique<Model>(cfg);
        auto d=std::make_unique<Drawer>(cfg,*m);
        d->hwnd=CreateWindowExW(0,L"STATIC",L"",0,0,0,0,0,HWND_MESSAGE,nullptr,GetModuleHandleW(nullptr),nullptr);
        CHECK(d->hwnd);
        cove::FindShortcut binding;
        int binds=0,unbinds=0;bool allow=true;
        auto bind=[&](UINT mods,UINT key){++binds;return allow&&(mods&MOD_NOREPEAT)&&key!=0;};
        auto unbind=[&]{++unbinds;};
        CHECK(binding.Sync(1,bind,unbind)&&binding.Accept(1,MAKELPARAM(MOD_WIN|MOD_ALT,'F')));
        CHECK(!binding.Accept(0,MAKELPARAM(MOD_WIN|MOD_ALT,'F'))&&!binding.Accept(1,MAKELPARAM(MOD_CONTROL,'F')));
        CHECK(!binding.Sync(1,bind,unbind)&&binds==1);
        allow=false;CHECK(binding.Sync(2,bind,unbind)&&!binding.registered&&unbinds==1);
        CHECK(!binding.Sync(2,bind,unbind)&&binds==2);
        allow=true;CHECK(binding.Sync(4,bind,unbind)&&binding.Accept(4,MAKELPARAM(MOD_CONTROL,VK_SPACE)));
        CHECK(binding.Sync(0,bind,unbind)&&!binding.registered&&unbinds==2&&binds==3);
        d->opened=true;d->page=M::kPgHome;m->field=M::kFieldTodo;m->fieldEdit=L"draft";
        d->KeyFind();CHECK(d->page==M::kPgHome&&m->fieldEdit==L"draft");
        m->field=M::kFieldNone;d->KeyFind();
        CHECK(d->opened&&d->page==M::kPgFind&&d->findFocusRequested&&m->field==M::kFieldCommand);
        d->findFocusRequested=false;
        puts("Find shortcut: mocked registration, clash, disabled, stale message, draft protection and route passed");
        {
            using namespace cove::indexed;
            auto sample=std::make_shared<Result>();
            wchar_t root[MAX_PATH]{};CHECK(GetSystemDirectoryW(root,MAX_PATH));
            const auto linkPath=std::filesystem::absolute(L"build").wstring()+L"\\icon-"+std::to_wstring(GetCurrentProcessId())+L".lnk";
            CHECK(!std::filesystem::exists(linkPath));
            ComPtr<IShellLinkW> shortcut;ComPtr<IPersistFile> persist;
            HR(CoCreateInstance(CLSID_ShellLink,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&shortcut)));
            HR(shortcut->SetPath((std::wstring(root)+L"\\notepad.exe").c_str()));
            HR(shortcut.As(&persist));HR(persist->Save(linkPath.c_str(),TRUE));persist.Reset();shortcut.Reset();
            sample->hits.push_back({linkPath,L"Fixture",false,true,Target::StartApp});
            ComPtr<IWICBitmap> bm;HR(gfx::Wic()->CreateBitmap(40,40,GUID_WICPixelFormat32bppPBGRA,WICBitmapCacheOnLoad,&bm));
            ComPtr<ID2D1RenderTarget> target;HR(gfx::D2D()->CreateWicBitmapRenderTarget(bm.Get(),D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE),&target));
            Canvas canvas(target.Get());
            cove::find_art::Visible(sample,0,1,d->hwnd,WM_APP_INDEXEDFIND);
            ID2D1Bitmap* bitmap=nullptr;
            for(int attempt=0;attempt<100&&!bitmap;++attempt){
                bitmap=cove::find_art::Bitmap(canvas,sample->hits.front());
                if(!bitmap)Sleep(10);
            }
            const bool cached=bitmap&&bitmap==cove::find_art::Bitmap(canvas,sample->hits.front());
            cove::find_art::Reset();CHECK(!cove::find_art::Bitmap(canvas,sample->hits.front()));
            CHECK(DeleteFileW(linkPath.c_str()));
            printf("Synthetic local shortcut native pixels cached=%d (missing icon falls back)\n",cached);
        }
        CHECK(FindKeyboard(*d)==0);
        CHECK(RapidTabs(*d)==0);
        return 0;
    }
    static int FloatingReveal(Drawer& d,bool physical=false){
        auto& m=d.model;
        CHECK(d.desk&&d.desk->Up()&&!d.opened&&m.contextualIsland&&!d.Side());
        POINT previous{};if(physical)CHECK(GetCursorPos(&previous));
        struct Restore {
            Drawer& d;Model& m;POINT cursor;
            int pin,desktopPin,floatDesk,floatApp,gapDesk,gapApp;
            bool held,physical,finished=false;
            bool Finish(){
                if(finished)return true;
                finished=true;
                KillTimer(d.hwnd,Drawer::kLongTimer);
                d.longHeld=held;
                m.contextPin=pin;m.pillDesk=desktopPin;m.islandFloat=floatDesk;m.islandAppFloat=floatApp;
                m.islandGap=gapDesk;m.islandAppGap=gapApp;
                d.desk->Want(false,d.mon,true);
                d.SyncStay();
                if(held)SetTimer(d.hwnd,Drawer::kLongTimer,cove::CompactRevealDelay(
                    m.IslandLingerMs((UINT)d.cfg.closeMs),m.IslandFloatFor(!d.deskView)!=0,true),nullptr);
                const bool moved=!physical||SetCursorPos(cursor.x,cursor.y)!=FALSE;
                return d.desk->Up()&&moved;
            }
            ~Restore(){if(!finished){try{Finish();}catch(...){if(physical)SetCursorPos(cursor.x,cursor.y);}}}
        } restore{d,m,previous,m.contextPin,m.pillDesk,m.islandFloat,m.islandAppFloat,
            m.islandGap,m.islandAppGap,d.longHeld,physical};
        m.contextPin=m.pillDesk=0;
        m.islandFloat=m.islandAppFloat=1;m.islandGap=m.islandAppGap=40;
        d.desk->Want(false,d.mon,true);
        d.ShowIsland();
        CHECK(d.longHeld&&d.desk->Up());
        d.SyncStay(); // the primary strip relinquishes its input region
        CHECK(d.desk->Screen()==d.mon);
        RECT strip{};CHECK(GetWindowRect(d.hwnd,&strip));
        POINT gap{},away{};
        CHECK(IslandChecks::FloatingGap(*d.desk,strip,gap,away));
        auto move=[&](POINT point){
            if(!SetCursorPos(point.x,point.y))return false;
            POINT actual{};
            if(!GetCursorPos(&actual))return false;
            const bool reached=actual.x==point.x&&actual.y==point.y;
            if(!reached)printf("Floating reveal cursor readback mismatch: dx=%ld dy=%ld (desktop input/clip interference)\n",
                actual.x-point.x,actual.y-point.y);
            return reached;
        };
        // The usual native test uses exact screen points rather than moving
        // the global pointer, which can be clipped by another desktop owner.
        // An explicit diagnostic mode still exercises real cursor acquisition.
        if(physical)CHECK(move(gap));
        const auto bodyAt=[&](POINT point){return physical?d.desk->MouseOn():d.desk->MouseOnAt(point);};
        const auto approachAt=[&](POINT point){return physical?d.desk->MouseApproaching():d.desk->MouseApproachingAt(point);};
        const auto stripAt=[&](POINT point){return physical?d.MouseIn():d.MouseInAt(point);};
        const auto tickAt=[&](POINT point){
            if(physical)SendMessageW(d.hwnd,WM_TIMER,Drawer::kLongTimer,0);
            else d.LongRevealAt(point,true); // exact same production timer decision
        };
        const bool body=bodyAt(gap),approach=approachAt(gap),stripOwns=stripAt(gap);
        printf("Floating reveal %s air-gap predicates: body=%d approach=%d strip=%d\n",
            physical?"physical cursor":"explicit screen point",body,approach,stripOwns);
        CHECK(!body);
        CHECK(approach);
        CHECK(!stripOwns);
        tickAt(gap);
        CHECK(d.longHeld&&d.desk->Up()&&WindowFromPoint(gap)!=d.desk->Window());
        if(physical)CHECK(move(away));
        CHECK(!bodyAt(away)&&!approachAt(away)&&!stripAt(away));
        tickAt(away);
        CHECK(!d.longHeld&&!d.desk->Up());
        CHECK(restore.Finish());
        puts("Detached island remains open through the native pointer gap and closes outside");
        return 0;
    }
    static int DodgeRouting(Drawer& d){
        CHECK(d.desk&&d.desk->Up()&&!d.opened);
        HWND pill=d.desk->Window();
        auto empty=[](HWND window){RECT bounds{};return GetWindowRgnBox(window,&bounds)==NULLREGION;};
        d.DodgeFrom(true,pill);
        CHECK(d.dodging&&d.dodgeHover&&empty(pill)&&empty(d.hwnd));
        // Drive the real timer handler's policy while the pointer stays over
        // the covered pixels; no synthetic system-wide Alt injection.
        POINT before{};CHECK(GetCursorPos(&before));
        CHECK(SetCursorPos((d.dodgeAt.left+d.dodgeAt.right)/2,(d.dodgeAt.top+d.dodgeAt.bottom)/2));
        d.DodgeTick(true);
        CHECK(d.dodging&&empty(pill)&&empty(d.hwnd));
        const int appPin=d.model.contextPin,homePin=d.model.pillDesk;
        d.DodgeTick(false);
        CHECK(!d.dodging&&!d.dodgeHover&&!d.dodgeReturning&&empty(pill)&&empty(d.hwnd));
        CHECK(d.model.contextPin==appPin&&d.model.pillDesk==homePin);
        CHECK(SetCursorPos(before.x,before.y));
        // Capture/away must supersede an unfinished hover return and hide
        // synchronously. Its explicit restoration retains original behavior.
        d.DodgeFrom(true,pill);
        d.Dodge(0);
        CHECK(d.dodging&&!d.dodgeHover&&empty(pill)&&empty(d.hwnd));
        d.EndDodge();
        CHECK(!d.dodging&&!d.dodgeReturning);
        d.SyncStay();
        puts("Drawer Alt-hover routing and capture supersession preserve empty native regions");
        return 0;
    }
    static int InternalCompletion(Drawer& d){
        auto& m=d.model;
        m.notify=d.hwnd;d.hidden=false;d.overFull=false;m.coveMotion=2;
        d.pinNow=false;m.contextualIsland=true;
        d.Open();d.SetPage(M::kPgLinks);
        m.launchManaging=true;m.launchEditing=true;m.launchEditIndex=0;
        CHECK(!m.launchLinks.empty());m.launchDraft=m.launchLinks.front();
        m.field=M::kFieldLinkName;m.fieldEdit=L"Synthetic internal save";
        m.ResetTextEdit();d.typing=true;d.keys=false;d.typingFrom=nullptr;
        CHECK(m.CommitLaunchEdit()&&!m.launchEditing&&m.launchLinks.front().name==L"Synthetic internal save");
        // Exercise the exact completion focus transition with a synthetic
        // foreground identity. No real outside app gets activated in tests.
        d.typing=false;CHECK(d.RetainCompletedEdit(d.hwnd));
        CHECK(d.opened&&d.keys&&d.completedEditHold&&d.page==M::kPgLinks&&m.launchManaging);
        CHECK(!d.RetainCompletedEdit(nullptr));
        // A genuine outside activation, unlike Save, clears the hold and closes.
        d.input={};d.Handle(WM_ACTIVATE,WA_INACTIVE,0);
        CHECK(!d.opened&&!d.completedEditHold&&!d.keys);
        // Same shared completion path applies to another internal editor.
        d.Open();m.field=M::kFieldAlarmLabel;m.fieldEdit=L"Synthetic alarm";
        m.CommitField();CHECK(m.field==M::kFieldNone);
        CHECK(d.RetainCompletedEdit(d.hwnd)&&d.opened&&d.completedEditHold);
        d.Close();CHECK(!d.opened&&!d.completedEditHold);
        puts("Internal Save and form completion stay open; outside activation and explicit Close dismiss: PASS");
        return 0;
    }
    static int LaunchTextInteraction(Drawer& d){
        auto& m=d.model;
        m.notify=d.hwnd;d.hidden=false;d.overFull=false;m.coveMotion=2;
        d.Open();d.SetPage(M::kPgLinks);
        m.launchEditing=true;m.launchEditIndex=-1;m.launchDraft={L"AlphaBeta",L"https://example.com/"};
        m.field=M::kFieldLinkName;m.fieldEdit=m.launchDraft.name;m.ResetTextEdit();
        d.typing=true; // simulate the explicitly acquired keyboard; no real focus/clipboard
        d.Handle(WM_KEYDOWN,VK_HOME,1);d.Handle(WM_CHAR,L'Z',1);
        CHECK(m.fieldEdit==L"ZAlphaBeta"&&m.textEdit.caret==1);
        d.Handle(WM_KEYDOWN,VK_DELETE,1);CHECK(m.fieldEdit==L"ZlphaBeta");
        d.Handle(WM_CHAR,1,1);CHECK(m.textEdit.Length()==m.fieldEdit.size());
        d.Handle(WM_CHAR,L'Q',1);CHECK(m.fieldEdit==L"Q");
        d.Handle(WM_ACTIVATE,WA_INACTIVE,0);
        CHECK(m.textFocusSuspended&&!d.typing&&m.launchEditing&&m.fieldEdit==L"Q");
        d.Handle(WM_CHAR,L'X',1);CHECK(m.fieldEdit==L"Q");
        // Explicit reacquisition gesture state, paired with offscreen field hit tests.
        m.textFocusSuspended=false;d.typing=true;d.Handle(WM_CHAR,L'Y',1);CHECK(m.fieldEdit==L"QY");
        d.Handle(WM_KEYDOWN,VK_ESCAPE,1);CHECK(!m.launchEditing);
        // Actual shortcut dispatcher: deliberately selected item moves by a
        // single slot. Repeats, other modifiers and drag sessions cannot save.
        const auto prior=m.launchLinks;
        const auto registry=sys::ReadText(L"CoveLaunchLinks");
        const std::vector<cove::launch::Link> original={{L"A",L"https://a.example/",L"i"},{L"B",L"https://b.example/",L"g"}};
        CHECK(m.SaveLaunchLinks(original,0));
        m.launchManaging=true;m.launchEditing=false;
        const auto attempts=sys::shortcutSaveAttempts;
        CHECK(!d.LaunchOrderKey(VK_DOWN,false,false,false,false));
        CHECK(!d.LaunchOrderKey(VK_DOWN,true,true,false,false));
        CHECK(!d.LaunchOrderKey(VK_DOWN,true,false,true,false));
        CHECK(d.LaunchOrderKey(VK_DOWN,true,false,false,true)&&m.launchLinks==original);
        m.launchDrag.Begin(0,10,10);
        CHECK(d.LaunchOrderKey(VK_DOWN,true,false,false,false)&&m.launchLinks==original);
        m.launchDrag.Reset();
        CHECK(sys::shortcutSaveAttempts==attempts);
        CHECK(d.LaunchOrderKey(VK_DOWN,true,false,false,false)&&m.launchSelected==1&&m.launchLinks[1]==original[0]);
        CHECK(d.ui.Focused()==Ui::Id("launch.tile",1)&&sys::shortcutSaveAttempts==attempts+1);
        CHECK(d.LaunchOrderKey(VK_DOWN,true,false,false,false)&&sys::shortcutSaveAttempts==attempts+1);
        sys::failShortcutSave=true;
        CHECK(d.LaunchOrderKey(VK_UP,true,false,false,false)&&m.launchSaveFailed&&m.launchSelected==1&&m.launchLinks[1]==original[0]);
        sys::failShortcutSave=false;
        CHECK(d.LaunchOrderKey(VK_UP,true,false,false,false)&&m.launchSelected==0&&m.launchLinks==original&&!m.launchSaveFailed);
        m.launchManaging=false;CHECK(!d.LaunchOrderKey(VK_DOWN,true,false,false,false));
        m.launchLinks=prior;CHECK(sys::TrySaveText(L"CoveLaunchLinks",registry));
        d.Close();return LaunchTextChecks(m);
    }
    static int FindLaunchInteraction(Drawer& d){
        auto& m=d.model;
        const auto path=verification::root+L"\\find-synthetic.txt";
        HANDLE file=CreateFileW(path.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
        CHECK(file!=INVALID_HANDLE_VALUE);CloseHandle(file);
        const HWND priorNotify=m.notify;
        m.notify=d.hwnd;d.hidden=false;d.overFull=false;m.coveMotion=2;
        const auto oldPin=d.pinNow;const auto oldContext=m.contextualIsland;const auto oldPinnedPref=m.pinned;
        const auto oldMock=verification::deferredFindLaunchSuccess;
        auto prepare=[&]{
            if(!d.opened)d.Open();
            d.SetPage(M::kPgFind);d.findFocusRequested=false;
            m.field=M::kFieldCommand;m.fieldEdit=path;m.coveResult=0;
            m.indexedFind.Request(path,d.hwnd,WM_APP_INDEXEDFIND);
            std::shared_ptr<const cove::indexed::Result> result;
            for(int i=0;i<100;++i){
                result=m.indexedFind.Snapshot(path);
                if(result&&result->status==cove::indexed::Status::Ready)break;
                Sleep(10);
            }
            if(!result||result->status!=cove::indexed::Status::Ready||result->hits.size()!=1)return false;
            d.Frame();
            return d.opened&&d.page==M::kPgFind&&m.coveFindIds.size()==1;
        };
        // Wheel directly over the navigation rail (old path called WheelPages)
        // and a touchpad side swipe must keep the current query.
        m.contextualIsland=true;d.pinNow=false;
        d.Open();d.SetPage(M::kPgFind);d.findFocusRequested=false;
        m.field=M::kFieldCommand;m.fieldEdit=L"all commands";m.coveResult=0;d.Frame();
        struct CursorRestore { POINT where{}; CursorRestore(){GetCursorPos(&where);} ~CursorRestore(){SetCursorPos(where.x,where.y);} } cursorRestore;
        const auto rail=d.RailBox();
        const auto railOrg=d.BodyOrg((std::clamp)(d.spring.value,0.f,d.Depth()+d.overshoot));
        POINT wheelAt{static_cast<LONG>((railOrg.x+(rail.left+rail.right)*.5f)*d.scale),
                      static_cast<LONG>((railOrg.y+(rail.top+rail.bottom)*.5f)*d.scale)};
        ClientToScreen(d.hwnd,&wheelAt);
        CHECK(SetCursorPos(wheelAt.x,wheelAt.y)&&d.MouseIn());
        const auto coords=MAKELPARAM(wheelAt.x,wheelAt.y);
        d.Handle(WM_MOUSEWHEEL,MAKEWPARAM(0,static_cast<WORD>(-WHEEL_DELTA)),coords);
        CHECK(d.page==M::kPgFind&&m.fieldEdit==L"all commands");
        d.Frame();
        CHECK(d.page==M::kPgFind&&m.fieldEdit==L"all commands"&&m.coveFindScroll>0.f);
        d.Handle(WM_MOUSEHWHEEL,MAKEWPARAM(0,WHEEL_DELTA),coords);
        m.field=M::kFieldCommand;
        d.Handle(WM_ACTIVATE,WA_INACTIVE,reinterpret_cast<LPARAM>(GetDesktopWindow()));
        CHECK(d.opened&&m.field==M::kFieldCommand&&m.fieldEdit==L"all commands");
        // Unpinned: failed launch keeps the query; no external call can occur
        // before the post-Present dispatch of the queued Enter intent.
        CHECK(prepare());
        const auto count=verification::deferredFindLaunches;
        verification::deferredFindLaunchSuccess=false;
        m.field=M::kFieldCommand;
        d.Handle(WM_KEYDOWN,VK_RETURN,1);
        CHECK(m.coveFindLaunch&&m.coveFindLaunch->hit.path==path&&verification::deferredFindLaunches==count);
        d.Frame();
        CHECK(verification::deferredFindLaunches==count+1&&d.opened&&m.fieldEdit==path&&m.coveMessage.find(L"Could not open")!=std::wstring::npos);
        // Superseded input cannot launch a previously queued result.
        m.field=M::kFieldCommand;cove::Submit(m);CHECK(m.coveFindLaunch);
        m.fieldEdit+=L"x";d.Frame();
        CHECK(verification::deferredFindLaunches==count+1&&d.opened&&!m.coveFindLaunch);
        // The rendered result row click uses the same deferred dispatch.
        CHECK(prepare());
        verification::deferredFindLaunchSuccess=true;
        const auto resultId=Ui::Id("cv.action",800+m.coveFindIds.front());
        auto item=std::find_if(d.ui.Items().begin(),d.ui.Items().end(),[&](const auto& hit){return hit.id==resultId;});
        CHECK(item!=d.ui.Items().end());
        const auto org=d.BodyOrg((std::clamp)(d.spring.value,0.f,d.Depth()+d.overshoot));
        d.input={};
        d.input.mouse=d.input.pressPos={org.x+(item->r.left+item->r.right)/2,org.y+(item->r.top+item->r.bottom)/2};
        d.input.pressed=d.input.down=true;d.Frame();
        CHECK(verification::deferredFindLaunches==count+1);
        d.input.pressed=false;d.QueueRelease(d.input.mouse); // same release-point capture as WM_LBUTTONUP
        d.Frame();
        CHECK(verification::deferredFindLaunches==count+2&&!d.opened&&m.fieldEdit.empty());
        // Pinned drawer stays available and keeps the selected query.
        // Exercise the actual legacy pinned placement, not an inconsistent mid-frame flag change.
        m.contextualIsland=false;m.pinned=1;d.ApplyPlace();
        CHECK(prepare()&&d.Pinned()&&!d.PlaceStale());
        m.field=M::kFieldCommand;cove::Submit(m);CHECK(m.coveFindLaunch);
        d.Frame();
        CHECK(verification::deferredFindLaunches==count+3&&d.opened&&m.field==M::kFieldNone&&m.fieldEdit==path);
        // Real Find render/Enter/dispatch with the existing no-shell verification seam.
        const auto savedLinks=m.launchLinks;
        m.launchLinks={{L"ZX",L"https://example.com/"},{L"Other",L"https://example.org/"}};
        m.field=M::kFieldCommand;m.fieldEdit=L"zx";m.coveFindSelection=-1;m.coveResult=0;m.coveFindIds.clear();
        d.Frame();
        CHECK(!m.coveFindIds.empty()&&m.coveFindIds.front()>=20000);
        const int websiteId=m.coveFindIds.front();
        cove::Submit(m);CHECK(m.coveFindLaunch&&m.coveFindLaunch->hit.target==cove::indexed::Target::Website);
        // Reordering a saved shortcut is not a change in its identity.
        std::swap(m.launchLinks[0],m.launchLinks[1]);
        verification::deferredFindLaunchSuccess=false;d.Frame();
        CHECK(verification::deferredFindLaunches==count+4&&d.opened&&m.fieldEdit==L"zx");
        cove::Submit(m);CHECK(m.coveFindLaunch&&m.coveFindLaunch->id==websiteId);
        m.launchLinks[1].url=L"https://example.net/";d.Frame();
        CHECK(verification::deferredFindLaunches==count+4&&!m.coveFindLaunch&&d.opened);
        m.coveFindSelection=-1;m.coveFindIds.clear();m.coveResult=0;d.Frame();
        verification::deferredFindLaunchSuccess=true;
        cove::Submit(m);CHECK(m.coveFindLaunch&&m.coveFindLaunch->hit.path==L"https://example.net/");
        d.Frame();CHECK(verification::deferredFindLaunches==count+5&&d.opened&&m.field==M::kFieldNone);
        CHECK(m.coveFindHistory.Entries().size()==1&&m.coveFindHistory.Entries().front().query==L"zx");
        m.launchLinks=savedLinks;
        d.Close();m.pinned=oldPinnedPref;m.contextualIsland=oldContext;d.pinNow=oldPin;
        m.notify=priorNotify;
        verification::deferredFindLaunchSuccess=oldMock;
        DeleteFileW(path.c_str()); // only the newly-created synthetic fixture
        puts("Find deferred Enter/click launch, failure retention, supersession and pinned behavior passed");
        return 0;
    }
    // Programmatic page visits do not carry the user input rights needed by
    // SetForegroundWindow. Exercise an explicit click on the owned field if
    // the OS refuses that synthetic activation; don't weaken the focus check.
    static int FocusFindByClick(Drawer& d){
        CHECK(d.opened&&d.page==M::kPgFind);
        auto item=std::find_if(d.ui.Items().begin(),d.ui.Items().end(),[](const auto& h){return h.id==Ui::Id("cv.command");});
        CHECK(item!=d.ui.Items().end());
        const auto org=d.BodyOrg((std::clamp)(d.spring.value,0.0f,d.Depth()+d.overshoot));
        POINT target{static_cast<LONG>(std::lround((org.x+(item->r.left+item->r.right)*.5f)*d.scale)),
                     static_cast<LONG>(std::lround((org.y+(item->r.top+item->r.bottom)*.5f)*d.scale))};
        CHECK(ClientToScreen(d.hwnd,&target)&&WindowFromPoint(target)==d.hwnd);
        CHECK(SetCursorPos(target.x,target.y));
        INPUT click[2]{};click[0].type=click[1].type=INPUT_MOUSE;
        click[0].mi.dwFlags=MOUSEEVENTF_LEFTDOWN;click[1].mi.dwFlags=MOUSEEVENTF_LEFTUP;
        CHECK(SendInput(2,click,sizeof(INPUT))==2);
        const auto until=GetTickCount64()+900;
        while(GetTickCount64()<until){
            MSG msg{};while(PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)){TranslateMessage(&msg);DispatchMessageW(&msg);}
            if(d.NeedsFrame()){
                HANDLE wait=d.FrameWait();if(!wait||WaitForSingleObject(wait,20)==WAIT_OBJECT_0)d.Frame();
            }
            if(d.model.field==M::kFieldCommand&&GetForegroundWindow()==d.hwnd)break;
            Sleep(5);
        }
        CHECK(d.model.field==M::kFieldCommand&&GetForegroundWindow()==d.hwnd);
        puts("Native Find explicit field click acquires real keyboard focus");
        return 0;
    }
    static int FindOutside(Drawer& d){
        CHECK(d.opened&&d.model.contextualIsland);
        d.model.covePage=-1;d.SetPage(M::kPgFind);
        d.model.fieldEdit=L"translate";
        RECT area{};CHECK(GetWindowRect(d.hwnd,&area));
        POINT previous{};GetCursorPos(&previous);
        MONITORINFO mi{};mi.cbSize=sizeof(mi);CHECK(GetMonitorInfoW(MonitorFromWindow(d.hwnd,MONITOR_DEFAULTTONEAREST),&mi));
        HWND other=CreateWindowExW(WS_EX_TOOLWINDOW,L"STATIC",L"Cove Find test",WS_POPUP,mi.rcWork.right-20,mi.rcWork.bottom-20,16,16,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
        CHECK(other);
        // The native activation message, not a simulated global mouse hook.
        CHECK(SetCursorPos(mi.rcWork.right-2,mi.rcWork.bottom-2)&&!d.MouseIn());
        SendMessageW(d.hwnd,WM_ACTIVATE,WA_INACTIVE,reinterpret_cast<LPARAM>(other));
        CHECK(!d.opened&&d.model.field==M::kFieldNone&&d.model.fieldEdit.empty());
        DestroyWindow(other);SetCursorPos(previous.x,previous.y);
        puts("Find outside external activation closes and releases command input");
        return 0;
    }
    static int Onboarding(Drawer& d) {
        CHECK(d.opened);
        int oldPage=d.page;
        d.model.tourNext=1; // a fresh profile's pending invitation
        d.TourStart();
        CHECK(d.tourSeen&&d.tourStep==0&&!d.model.tourNext&&sys::ReadNum(L"TourNext",-1)==0);
        d.TourGo(1,1);
        CHECK(d.tourStep==1&&d.page==M::kPgHome);
        d.TourGo(2,1);
        CHECK(d.tourStep==2&&d.page==M::kPgShelf);
        d.TourGo(3,1);
        CHECK(d.tourStep==3&&d.page==M::kPgFind);
        d.TourGo(4,1);
        CHECK(d.tourStep==4&&d.model.settingsOpen&&d.tourSettingsOwned);
        d.TourGo(3,-1);
        CHECK(d.tourStep==3&&d.page==M::kPgFind&&!d.model.settingsOpen&&!d.tourSettingsOwned);
        d.TourEnd();
        CHECK(d.tourStep<0&&!d.model.tourNext&&!d.completion.start);
        d.TourStart(); // explicit replay with no pending flag
        CHECK(d.tourStep==0 && !d.tourFirst && !d.completion.start);
        d.TourEnd();
        d.SetPage(oldPage);
        puts("Onboarding first invitation consumption, navigation, skip and replay verified");
        return 0;
    }
    static int StartupShelf(Drawer& d){
        CHECK(!d.opened&&d.page==M::kPgShelf&&d.model.OpenPage()==M::kPgShelf&&d.desk);
        IslandChecks::OpenOrdinary(*d.desk);CHECK(d.opened&&d.page==M::kPgShelf);
        puts("First real desktop-island entry honors persisted Shelf");return 0;
    }
    static int InitialTabWindow(Drawer& d) {
        auto& m=d.model;
        CHECK(!d.opened && m.contextualIsland && !d.quickShelfActive);
        const int priorChoice=m.initialTab,priorRemember=m.rememberPage,priorLast=m.lastPage;
        const int priorPending=m.covePage;
        const auto priorNumbers=sys::nums;
        const int pages[]={M::kPgHome,M::kPgToday,M::kPgShelf,M::kPgControls,M::kPgClassic,M::kPgScenes};
        m.rememberPage=1;m.lastPage=M::kPgControls; // legacy settings must not win
        m.covePage=-1;d.pageSet=false;
        for(int i=0;i<6;++i){
            m.SetPref(m.initialTab,L"CoveInitialTab",i);
            CHECK(sys::ReadNum(L"CoveInitialTab",-1)==i && m.OpenPage()==pages[i]);
            d.Open();CHECK(d.opened && d.page==pages[i]);
            d.SetPage(M::kPgToday);d.Open();CHECK(d.page==M::kPgToday); // already open
            d.Close();CHECK(!d.opened && m.initialTab==i && m.lastPage==M::kPgControls);
        }
        m.SetPref(m.initialTab,L"CoveInitialTab",2);
        CHECK(d.desk);
        IslandChecks::OpenOrdinary(*d.desk);CHECK(d.opened&&d.page==M::kPgShelf);
        d.SetPage(M::kPgToday);d.Close();
        CHECK(!d.opened);d.afterGame=true; // a contextual ordinary open does not jump to legacy Games
        IslandChecks::OpenOrdinary(*d.desk);CHECK(d.opened&&d.page==M::kPgShelf);d.Close();
        m.SetPref(m.initialTab,L"CoveInitialTab",4);
        // Explicit direct opens (island context/drag/studio) override the preference.
        m.covePage=M::kPgShelf;d.Open();CHECK(d.opened && d.page==M::kPgShelf);d.Close();
        d.SetPage(M::kPgToday);d.pageSet=true;d.Open();CHECK(d.opened&&d.page==M::kPgToday);d.Close();
        d.Open();CHECK(d.opened&&d.page==M::kPgClassic);d.Close();
        m.initialTab=priorChoice;m.rememberPage=priorRemember;m.lastPage=priorLast;m.covePage=priorPending;
        sys::nums=priorNumbers;
        d.page=m.OpenPage();d.prevPage=d.page;d.pageSet=false;
        puts("Six initial tabs, legacy preference isolation, ordinary reopening and direct opens passed");
        return 0;
    }
    static int MotionWindow(Drawer& d) {
        CHECK(!d.opened && !d.quickShelfActive);
        auto& m=d.model;
        const int oldMode=m.coveMotion,oldReduce=m.reduceMotion,oldSpeed=m.motionSpeed;
        m.coveMotion=0;m.reduceMotion=0;m.motionSpeed=100;
        MotionTrace peek,reverse,hide;
        verification::perf=true;
        auto run=[&](MotionTrace& trace,int count=0) {
            const auto end=GetTickCount64()+5000;
            const size_t initial=trace.submits.size();
            while(GetTickCount64()<end && d.NeedsFrame()){
                HANDLE wait=d.FrameWait();
                if(wait && WaitForSingleObject(wait,100)!=WAIT_OBJECT_0)continue;
                const auto before=verification::drawerFrames;
                const float beforeDepth=d.spring.value;
                const bool budgeted=m.contextualIsland&&!d.peeking&&!d.alarmBanner&&!d.alarmLook;
                d.Frame();
                if(budgeted&&std::fabs(d.spring.value-beforeDepth)>anim::kDrawerPresentStep+.3f){
                    printf("Drawer present budget exceeded: %.2f dip\n",std::fabs(d.spring.value-beforeDepth));
                    return false;
                }
                if(verification::drawerFrames==before)continue;
                trace.Presented(d.spring.value,verification::drawerSubmitMs);
                if(count>0){
                    if(trace.submits.size()-initial==static_cast<size_t>(count))return true;
                }else if(d.spring.value==d.spring.target && d.spring.vel==0)return true;
            }
            return false;
        };
        for(int cycle=0;cycle<5;++cycle){
            peek.Begin(d.spring.value);
            CHECK(d.Peek(L"Test reminder",L"Animation check"));
            CHECK(run(peek) && d.peeking && d.spring.value>0);
            hide.Begin(d.spring.value);
            d.Close(false);CHECK(run(hide) && d.spring.value==0);
            d.SetPage(M::kPgHome);d.pageSet=true;
            d.Open();reverse.Begin(d.spring.value);
            CHECK(run(reverse,3) && d.opened);
            // Retarget by actual pose, so a fast monitor cannot reverse before
            // the drawer has moved far enough to show the direction change.
            for(int n=0;n<80 && d.spring.value<d.spring.target*.35f;++n)CHECK(run(reverse,1));
            CHECK(d.spring.value>0 && d.spring.value<d.spring.target);
            const float opening=d.spring.value;
            d.Close(false);CHECK(d.spring.value==opening);
            CHECK(run(reverse,2));
            for(int n=0;n<80 && d.spring.value>=opening;++n)CHECK(run(reverse,1));
            CHECK(d.spring.value>1 && d.spring.value<opening);
            const float closing=d.spring.value;
            d.pageSet=true;d.Open();CHECK(d.spring.value==closing);
            CHECK(run(reverse) && d.opened && d.pageDrawn==M::kPgHome);
            hide.Begin(d.spring.value);
            d.Close(false);CHECK(run(hide) && d.spring.value==0);
        }
        if(m.contextualIsland){
            // The actual notification entry point reads the current island
            // context, not the legacy panel preference. Verify both states.
            const int oldFloat=m.islandFloat,oldAppFloat=m.islandAppFloat;
            const int oldGap=m.islandGap,oldAppGap=m.islandAppGap;
            m.islandGap=24;m.islandAppGap=16;
            for(int floating:{0,1}){
                m.islandFloat=floating;m.islandAppFloat=floating;
                MotionTrace placement;
                placement.Begin(d.spring.value);
                CHECK(d.Peek(L"Timer finished",L"Placement check"));
                const float gap=floating ? m.IslandGapFor(!d.deskView)/d.Zoom() : 0.f;
                CHECK(std::fabs(d.peekFloatGap-gap)<.01f);
                CHECK(std::fabs(d.spring.target-(d.Side()?d.kPeekSide:d.kPeekH)-gap)<.01f);
                CHECK(run(placement)&&d.peeking);
                CHECK(d.FloatingNotice()==(floating!=0));
                const float span=d.Span()-2*d.insetX;
                auto shape=d.BuildShape(d.spring.value,span);
                D2D1_RECT_F bounds{};
                CHECK(shape&&SUCCEEDED(shape->GetBounds(nullptr,&bounds)));
                CHECK(std::fabs(bounds.top-gap)<.1f);
                if(floating){
                    // Actual native hit region leaves the gap click-through.
                    HRGN region=CreateRectRgn(0,0,0,0);
                    CHECK(region&&GetWindowRgn(d.hwnd,region)!=ERROR);
                    const int along=static_cast<int>(d.winW*d.scale/2);
                    const int outside=static_cast<int>(gap*d.scale/2);
                    const int inside=static_cast<int>((gap+18)*d.scale);
                    const int right=static_cast<int>(d.winH*d.scale);
                    if(d.edgeNow==0){CHECK(!PtInRegion(region,along,outside)&&PtInRegion(region,along,inside));}
                    else if(d.edgeNow==1){CHECK(!PtInRegion(region,outside,along)&&PtInRegion(region,inside,along));}
                    else {CHECK(!PtInRegion(region,right-outside,along)&&PtInRegion(region,right-inside,along));}
                    DeleteObject(region);
                }
                placement.Begin(d.spring.value);d.Close(false);
                CHECK(run(placement)&&d.spring.value==0&&d.peekFloatGap==0.f);
            }
            m.islandFloat=oldFloat;m.islandAppFloat=oldAppFloat;
            m.islandGap=oldGap;m.islandAppGap=oldAppGap;
        }
        verification::perf=false;
        m.coveMotion=oldMode;m.reduceMotion=oldReduce;m.motionSpeed=oldSpeed;
        CHECK(peek.Report("notification_peek","step_dip"));
        CHECK(reverse.Report("drawer_reversal","step_dip"));
        CHECK(hide.Report("retraction","step_dip"));
        return 0;
    }
    static int RapidLyrics(Drawer& d) {
        CHECK(d.opened);
        auto& m=d.model;
        const auto track=m.track;
        const auto priorArea=d.medAt;
        const int priorPage=d.page,enabled=m.mediaLyrics,delay=m.outDelayMs;
        const bool hadTrack=m.hasTrack;
        // A closed island is its own lyric consumer. Mock the worker with
        // original synthetic lines and count request offers without network.
        const int oldIslandLyrics=m.islandLyrics,oldCustom=m.islandCustom,oldFullLyrics=m.fullLyrics;
        m.islandLyrics=1;m.islandCustom=0;m.mediaLyrics=0;m.fullLyrics=0;
        d.Close(false);
        CHECK(!d.opened);
        m.lyricPreload.Reset();
        m.track={};m.track.title=L"Closed preload fixture";m.track.artist=L"Fixture";
        m.track.music=m.track.playing=m.hasTrack=true;m.track.rate=0;m.track.recordingId=8801;
        const unsigned initial=m.lyrics.VerifyRequests();
        m.PreloadLyrics(false,1000);m.PreloadLyrics(false,2499);
        CHECK(m.lyrics.VerifyRequests()==initial); // tolerate late metadata
        m.PreloadLyrics(false,2500);m.PreloadLyrics(false,2600);
        CHECK(m.lyrics.VerifyRequests()==initial+1);
        const auto unknown=sys::LyricSrc::Key(m.track.title,m.track.artist,L"",0);
        CHECK(m.lyrics.VerifyFixture(unknown,L"[00:00.00]Closed while waiting!"));
        int closedIcon=0;
        CHECK(!d.opened&&m.DeskItemText(M::kDLyrics,closedIcon)==L"Closed while waiting!");
        // Known length changes the exact cache identity; don't display the
        // unknown-length recording while waiting for that specific cut.
        m.track.duration=600000000;
        m.PreloadLyrics(false,2700);
        CHECK(m.lyrics.VerifyRequests()==initial+2&&m.DeskItemText(M::kDLyrics,closedIcon).empty());
        const auto exact=sys::LyricSrc::Key(m.track.title,m.track.artist,L"",60);
        CHECK(m.lyrics.VerifyFixture(exact,L"[00:00.00]Exact length? Yes!"));
        SendMessageW(d.Hwnd(),WM_APP_LYRICS,0,0);
        CHECK(!d.opened&&m.DeskItemText(M::kDLyrics,closedIcon)==L"Exact length? Yes!");
        m.mediaLyrics=1;d.SetPage(M::kPgMedia);d.pageSet=true;d.Open();
        CHECK(d.opened);d.medAt={};d.SyncMediaLyrics(9.);
        CHECK(d.medDoc&&d.medDoc->lines.front().text==L"Exact length? Yes!"&&m.lyrics.VerifyRequests()==initial+2);
        CHECK(m.lyrics.VerifyFixture(exact,L"[00:00.00]Different automatic synthetic variant!"));
        d.SyncMediaLyrics(9.3);
        CHECK(d.medDoc==m.CurrentLyricDoc()&&d.medDoc->lines.front().text==L"Exact length? Yes!");
        CHECK(m.DeskItemText(M::kDLyrics,closedIcon)==L"Exact length? Yes!");
        // Duration rounding and a late album tag from this exact recording
        // must not blank either the island or drawer, even between polls.
        m.track.duration=610000000;m.track.album=L"Late fixture album";
        d.SyncMediaLyrics(9.016);
        CHECK(m.CurrentLyricKey()==exact&&d.medDoc&&d.medDoc->lines.front().text==L"Exact length? Yes!");
        CHECK(m.DeskItemText(M::kDLyrics,closedIcon)==L"Exact length? Yes!");
        // Contradictory album metadata is not the same verified recording.
        m.track.album=L"Different fixture album";
        d.SyncMediaLyrics(9.032);
        CHECK(m.CurrentLyricKey()!=exact&&!d.medDoc);
        CHECK(m.DeskItemText(M::kDLyrics,closedIcon).empty());
        m.islandLyrics=0;m.mediaLyrics=0;m.fullLyrics=0;
        m.track.title=L"Privacy fixture";
        m.PreloadLyrics(false,5000);CHECK(m.lyrics.VerifyRequests()==initial+2);
        m.islandLyrics=oldIslandLyrics;m.islandCustom=oldCustom;m.fullLyrics=oldFullLyrics;
        m.lyricPreload.Reset();
        puts("Closed-panel lyric request, unknown-duration fallback, exact-duration cache and disabled privacy passed");
        m.track={};m.track.duration=600000000;m.track.music=m.track.playing=m.hasTrack=true;
        m.track.artist=L"Fixture";m.mediaLyrics=1;m.outDelayMs=0;
        d.page=M::kPgMedia;d.medAt={}; // test cache selection independently of layout
        const std::wstring lines[]={L"Wait! \u00bfQu\u00e9? \u2014 \u6771\u4eac",L"\u0645\u0631\u062d\u0628\u0627\u061f"};
        for(int i=0;i<2;++i){
            const auto key=sys::LyricSrc::Key(L"Fixture "+std::to_wstring(i),m.track.artist,L"",60);
            CHECK(m.lyrics.VerifyFixture(key,L"[00:00.00]"+lines[i]+L"\n[00:08.00]Next!"));
        }
        int icon=0;
        for(int i=0;i<12;++i){
            m.track.title=L"Fixture "+std::to_wstring(i%2);
            m.track.position=0;m.track.stamp=0;
            d.SyncMediaLyrics(10.0+i*.016);
            CHECK(d.medDoc && !d.medDoc->lines.empty() && d.medDoc->lines.front().text==lines[i%2]);
            CHECK(!m.track.cover && m.DeskItemText(M::kDLyrics,icon)==lines[i%2]);
            m.track.playing=false;CHECK(m.DeskItemText(M::kDLyrics,icon).empty());
            m.track.playing=true;m.track.position=85000000;
            CHECK(m.DeskItemText(M::kDLyrics,icon)==L"Next!");
        }
        m.track=track;m.hasTrack=hadTrack;m.mediaLyrics=enabled;m.outDelayMs=delay;
        m.compactLyricKey.clear();m.compactLyricDoc.reset();
        d.page=priorPage;d.medAt=priorArea;d.SyncMediaLyrics(11.);
        puts("Cached lyric switches, Unicode punctuation, RTL text, missing art, pause and seek passed");
        return 0;
    }
    static int CycleResources(Drawer& d) {
        const int oldMotion=d.model.reduceMotion;
        d.model.reduceMotion=1; // actual open/close and present, not a frame-pacing benchmark
        d.Close();
        auto pump=[&](int maxFrames){
            for(int i=0;i<maxFrames;++i){
                MSG message{};
                while(PeekMessageW(&message,nullptr,0,0,PM_REMOVE)){TranslateMessage(&message);DispatchMessageW(&message);}
                if(!d.NeedsFrame())break;
                const auto wait=d.FrameWait();
                if(!wait||WaitForSingleObject(wait,80)==WAIT_OBJECT_0)d.Frame();
            }
        };
        auto sample=[](PROCESS_MEMORY_COUNTERS_EX& mem,DWORD& handles){
            mem.cb=sizeof(mem);
            return K32GetProcessMemoryInfo(GetCurrentProcess(),reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&mem),sizeof(mem))
                && GetProcessHandleCount(GetCurrentProcess(),&handles);
        };
        for(int i=0;i<5;++i){d.Open();pump(4);d.Close();pump(4);}
        PROCESS_MEMORY_COUNTERS_EX before{},after{};DWORD h0=0,h1=0;
        CHECK(sample(before,h0));
        const DWORD g0=GetGuiResources(GetCurrentProcess(),GR_GDIOBJECTS);
        const auto started=GetTickCount64();
        for(int i=0;i<100;++i){
            d.Open();CHECK(d.opened);pump(4);
            d.Close();CHECK(!d.opened);pump(4);
        }
        pump(20);
        // Drop drawer-device caches at the settled hidden boundary before measuring residual allocation.
        d.FreeDev();
        CHECK(sample(after,h1));
        const DWORD g1=GetGuiResources(GetCurrentProcess(),GR_GDIOBJECTS);
        printf("Drawer cycle resources: 100 cycles, %llu ms, handles %lu -> %lu, GDI %lu -> %lu, private %llu -> %llu bytes, working set %llu -> %llu bytes\n",
               static_cast<unsigned long long>(GetTickCount64()-started),h0,h1,g0,g1,
               static_cast<unsigned long long>(before.PrivateUsage),static_cast<unsigned long long>(after.PrivateUsage),
               static_cast<unsigned long long>(before.WorkingSetSize),static_cast<unsigned long long>(after.WorkingSetSize));
        d.model.reduceMotion=oldMotion;
        return 0;
    }
    static int Anchors(Drawer& d) {
        const int original=d.model.islandPos, originalApp=d.model.islandAppPos;
        const int originalWidth=d.model.islandWidth, originalAppWidth=d.model.islandAppWidth;
        const bool originalContext=d.deskView;
        // Exercise both independently persisted contexts. A desktop-only fixture
        // is no longer valid once an app anchor has been explicitly saved.
        d.model.islandWidth=360;d.model.islandAppWidth=420;
        for(bool apps : {false,true}) {
            d.deskView=!apps;
            for(int pos : {0,150,500,850,1000}) {
                if(apps){d.model.islandAppPos=pos;d.model.islandPos=500;}
                else{d.model.islandPos=pos;d.model.islandAppPos=500;}
                d.Resize(Drawer::kStrip,false);
                RECT strip{};
                CHECK(GetWindowRect(d.Hwnd(),&strip));
                const float nativeScale=d.scale/d.Zoom();
                const int widthDip=apps?420:360;
                float center=cove::IslandCenter(d.monitor.left,d.monitor.right,widthDip,pos,nativeScale);
                CHECK(strip.right-strip.left==std::min((int)std::lround(widthDip*nativeScale),(int)(d.monitor.right-d.monitor.left)));
                CHECK(std::abs((strip.left+strip.right)/2.f-center)<=1.f);
                CHECK(strip.left>=d.monitor.left && strip.right<=d.monitor.right);
                RECT expanded=d.Footprint();
                CHECK(expanded.left==cove::SurfaceLeft(d.monitor.left,d.monitor.right,expanded.right-expanded.left,center));
                if((pos==0 || pos==1000) && strip.right-strip.left < (d.monitor.right-d.monitor.left)/2)
                    CHECK(!PtInRect(&strip,{(d.monitor.left+d.monitor.right)/2,strip.top}));
            }
        }
        // Same-width context transitions must move the real hover target, too.
        d.model.islandAppWidth=360;d.model.islandPos=150;d.model.islandAppPos=850;
        d.deskView=true;d.Resize(Drawer::kStrip,false);d.BuildStrips();
        RECT before{}, after{};CHECK(GetWindowRect(d.Hwnd(),&before));
        d.deskView=false;d.SyncStay();CHECK(GetWindowRect(d.Hwnd(),&after));
        const float target=cove::IslandCenter(d.monitor.left,d.monitor.right,360,850,d.scale/d.Zoom());
        CHECK(before.right-before.left==after.right-after.left && after.left>before.left);
        CHECK(std::abs((after.left+after.right)/2.f-target)<=1.f && d.anchorPosNow==850);
        const int edgeBefore=d.model.edge,haloBefore=d.model.haloEdge;
        d.model.haloEdge=-1;
        for(int edge:{1,2}) {
            d.model.edge=edge;d.ApplyPlace();
            for(const bool apps:{false,true}) {
                d.deskView=!apps;
                for(int pos:{0,150,500,850,1000}) {
                    if(apps)d.model.islandAppPos=pos;else d.model.islandPos=pos;
                    d.Resize(Drawer::kStrip,false);
                    RECT strip{};CHECK(GetWindowRect(d.Hwnd(),&strip));
                    const float nativeScale=d.nativeDpiScale;
                    const int width=cove::IslandAlongPixels(d.work.top,d.work.bottom,360,nativeScale);
                    CHECK(strip.bottom-strip.top==width);
                    CHECK(strip.top==cove::IslandAlongStart(d.work.top,d.work.bottom,width,360,pos,nativeScale,true));
                    CHECK(strip.top>=d.work.top && strip.bottom<=d.work.bottom);
                    CHECK(edge==1?strip.left==d.monitor.left:strip.right==d.monitor.right);
                    const auto footprint=d.Footprint();
                    CHECK(footprint.top==cove::IslandAlongStart(d.work.top,d.work.bottom,footprint.bottom-footprint.top,360,pos,nativeScale,false));
                    CHECK(footprint.top>=d.work.top && footprint.bottom<=d.work.bottom);
                }
            }
        }
        d.model.edge=edgeBefore;d.model.haloEdge=haloBefore;d.ApplyPlace();
        d.model.islandPos=original;d.model.islandAppPos=originalApp;
        d.model.islandWidth=originalWidth;d.model.islandAppWidth=originalAppWidth;d.deskView=originalContext;
        d.Resize(Drawer::kStrip,false);
        d.BuildStrips();
        // A saved pre-0.2.8 Hud=1 is safe on upgrade. No key hook or flyout.
        SendMessageW(d.Hwnd(), WM_APP_HUDVOL, 500, 0);
        SendMessageW(d.Hwnd(), WM_APP_HUDBRIGHT, 70, 0);
        CHECK(!d.peeking);
        puts("Native anchor strip, footprint, and legacy HUD upgrade checks passed");
        return 0;
    }
    static int CornerCoverage(Drawer& d) {
        auto& m=d.model;
        CHECK(d.opened&&!d.Side()&&m.contextualIsland&&!d.quickShelfActive);
        struct Restore {
            Drawer& d; Model& m; float scale; bool grow,islandLook,alarmLook,peeking,dragging; int home,apps;
            ~Restore(){d.scale=scale;d.grow=grow;d.islandLook=islandLook;d.alarmLook=alarmLook;d.peeking=peeking;d.dragging=dragging;m.islandFloat=home;m.islandAppFloat=apps;}
        } restore{d,m,d.scale,d.grow,d.islandLook,d.alarmLook,d.peeking,d.dragging,m.islandFloat,m.islandAppFloat};
        d.grow=d.islandLook=d.alarmLook=d.peeking=d.dragging=false; // actual settled expanded shape, not a previous transition
        for(int floating:{0,1})for(int dpi:{96,120,144,168,192,240,288}){
            m.islandFloat=m.islandAppFloat=floating;
            d.scale=dpi/96.f;
            const float span=d.W-142.25f,h=220.375f;
            const int guard=cove::drawer_corner::PixelGuard(d.scale);
            const auto shape=d.BuildShape(h,span);CHECK(shape);
            HRGN raw=d.BuildInputRegion(h,span,guard);CHECK(raw);
            struct Region {HRGN r;~Region(){DeleteObject(r);}} region{raw};
            const UINT pw=static_cast<UINT>(std::ceil(d.W*d.scale)),ph=static_cast<UINT>(std::ceil(h*d.scale))+static_cast<UINT>(guard+1);
            ComPtr<IWICBitmap> bmp;HR(gfx::Wic()->CreateBitmap(pw,ph,GUID_WICPixelFormat32bppPBGRA,WICBitmapCacheOnLoad,&bmp));
            ComPtr<ID2D1RenderTarget> rt;
            HR(gfx::D2D()->CreateWicBitmapRenderTarget(bmp.Get(),D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE,
                D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM,D2D1_ALPHA_MODE_PREMULTIPLIED),static_cast<float>(dpi),static_cast<float>(dpi)),&rt));
            rt->SetDpi(static_cast<float>(dpi),static_cast<float>(dpi));
            rt->BeginDraw();rt->Clear(D2D1::ColorF(0,0,0,0));
            rt->SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
            Canvas c(rt.Get());c.FillGeometry(shape.Get(),Color::Rgb(0x223344));
            c.StrokeGeo(shape.Get(),Color{1,1,1,.26f},cove::drawer_corner::RimDip,false);
            HR(rt->EndDraw());
            std::vector<BYTE> pixels(static_cast<size_t>(pw)*ph*4);
            HR(bmp->CopyPixels(nullptr,pw*4,static_cast<UINT>(pixels.size()),pixels.data()));
            bool partial=false;
            // Each row of the drawer body is contiguous. Its two extreme
            // painted pixels must survive clipping by the real HWND region.
            for(UINT y=0;y<ph;++y){
                UINT left=pw,right=0;
                for(UINT x=0;x<pw;++x){const BYTE alpha=pixels[(static_cast<size_t>(y)*pw+x)*4+3];if(alpha){left=std::min(left,x);right=x;partial=partial||alpha<255;}}
                if(left<pw){
                    for(UINT x:{left,right}){
                        if(!PtInRegion(raw,static_cast<int>(x),static_cast<int>(y))){
                            RECT rb{};GetRgnBox(raw,&rb);float dx=0,dy=0;rt->GetDpi(&dx,&dy);
                            printf("Corner clip floating=%d dpi=%d target=%g,%g pixel=%u,%u alpha=%u region=%ld,%ld,%ld,%ld guard=%d\n",floating,dpi,dx,dy,x,y,
                                   static_cast<unsigned>(pixels[(static_cast<size_t>(y)*pw+x)*4+3]),rb.left,rb.top,rb.right,rb.bottom,guard);
                            CHECK(false);
                        }
                    }
                }
            }
            CHECK(partial);
            const int left=static_cast<int>(std::lround(((d.W-span)/2+d.cfg.fillet)*d.scale));
            const int bottom=static_cast<int>(std::lround(h*d.scale));
            // Hollow corner space remains clickable-through; only the visible
            // AA fringe was retained, not a full rectangular input area.
            CHECK(!PtInRegion(raw,left,bottom-2));
            CHECK(!PtInRegion(raw,0,bottom/2));
            CHECK(PtInRegion(raw,static_cast<int>(pw/2),bottom/2));
            CHECK(!PtInRegion(raw,static_cast<int>(pw/2),bottom+guard+2));
            if(dpi==168)CHECK(SaveBitmap(bmp.Get(),pw,ph,floating?L"build\\175-DrawerFloatingCorner.png":L"build\\175-DrawerAttachedCorner.png")==0);
        }
        puts("Drawer vector fill and glass rim inside native shaped region across seven DPI scales");
        return 0;
    }
    static int AppearanceContinuity(Drawer& d) {
        auto& m=d.model;
        CHECK(d.opened);
        const auto saved=m.StyleCode();
        const int originalPage=d.page,follow=m.followSystem,contrast=m.a11yContrast,motion=m.reduceMotion,mode=m.coveMotion,adaptive=m.musicAdaptiveTheme;
        m.a11yContrast=M::kContrastOff;m.reduceMotion=0;m.coveMotion=0;m.musicAdaptiveTheme=0;
        m.settingsOpen=false;m.covePage=-1;d.SetPage(M::kPgFind);
        m.fieldEdit=L"themes";m.coveFindVisit=-1;m.coveFindIds.clear();m.coveFindUnavailable=false;
        CHECK(d.EnsureDev());
        d.SyncLook();
        auto* context=d.ctx.Get();auto* presenter=d.glass;
        // Exercise the production Find command's actual palette selection in
        // both directions and same-material alternatives; SyncLook cannot
        // discard the active rendering target under any of those selections.
        for(int pick:{4,5,18,19,4,5}) {
            m.fieldEdit=L"themes";m.coveResult=pick;m.coveFindVisit=-1;
            cove::Submit(m);d.SyncLook();d.SyncAccent();
            CHECK(d.lookNow==m.Look()&&d.ctx.Get()==context&&d.glass==presenter);
            CHECK(d.revealStage==0&&d.revealT==1);
        }
        // An inactive pinned Find can apply a swatch without pretending to own
        // keyboard focus. The search field itself is the explicit reacquire action.
        m.field=M::kFieldNone;m.fieldEdit=L"themes";m.coveResult=4;
        cove::Submit(m);CHECK(m.field==M::kFieldNone&&m.fieldEdit==L"themes");
        m.LoadStyle(saved);m.SetPref(m.followSystem,L"FollowWindows",follow);
        m.a11yContrast=contrast;m.reduceMotion=motion;m.coveMotion=mode;m.musicAdaptiveTheme=adaptive;
        m.field=M::kFieldNone;m.fieldEdit.clear();m.covePage=-1;d.SetPage(originalPage);
        d.SyncLook();d.SyncAccent();d.Repaint();
        puts("Find theme command rapid reversals preserve presenter and live grid");
        return 0;
    }
    static int NowArtworkHandoff(Drawer& d) {
        auto& m=d.model;
        CHECK(d.opened&&d.EnsureDev());
        const auto oldTrack=m.track;
        const bool oldHas=m.hasTrack;
        const int oldAdaptive=m.musicAdaptiveTheme,oldShow=m.showArt,oldReduce=m.reduceMotion,oldMotion=m.coveMotion,oldPage=d.page;
        m.musicAdaptiveTheme=1;m.showArt=1;m.reduceMotion=0;m.coveMotion=0;
        d.SetPage(M::kPgHome);
        // Tiny real WIC-readable BMPs, no external media or live service.
        auto art=[](uint8_t blue){
            return std::make_shared<const std::vector<uint8_t>>(std::vector<uint8_t>{
                'B','M',58,0,0,0,0,0,0,0,54,0,0,0,40,0,0,0,1,0,0,0,1,0,0,0,
                1,0,24,0,0,0,0,0,4,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
                blue,80,220,0});
        };
        m.hasTrack=true;m.track={};m.track.recordingId=91001;m.track.coverId=91001;
        m.track.sourceId=L"fixture-media-source";m.track.playing=true;m.track.title=L"First";
        m.track.cover=art(30);m.track.palette=theme::FromCol(Color::Rgb(0xD05020));
        d.SyncMusicTheme();d.SyncCover();CHECK(d.cover&&d.adaptiveCoverId==91001);
        m.track.recordingId=91002;m.track.coverId=0;m.track.cover.reset();m.track.palette.reset();m.track.title=L"Second";
        d.SyncMusicTheme();d.SyncCover();
        CHECK(!d.cover&&d.coverPrev&&d.artGap.Carry(GetTickCount64())&&d.adaptiveCoverId==91001);
        const auto limit=d.artGap.Deadline();
        m.track.recordingId=91003;m.track.title=L"Third";d.SyncMusicTheme();d.SyncCover();
        CHECK(!d.cover&&d.coverPrev&&d.artGap.Deadline()==limit);
        m.track.cover=art(200);m.track.coverId=91003;m.track.palette=theme::FromCol(Color::Rgb(0x2050D0));
        d.SyncMusicTheme();d.SyncCover();
        CHECK(d.cover&&d.coverPrev&&d.coverTurn&&d.adaptiveCoverId==91003&&!d.artGap.Pending(GetTickCount64()));
        m.track.recordingId=91004;m.track.sourceId=L"another-source";m.track.coverId=0;m.track.cover.reset();m.track.palette.reset();
        d.SyncMusicTheme();d.SyncCover();
        CHECK(!d.cover&&!d.coverPrev&&!d.coverBlurPrev&&d.adaptiveCoverId==0&&!d.artGap.Carry(GetTickCount64()));
        m.hasTrack=false;d.SyncMusicTheme();d.SyncCover();CHECK(!d.cover&&!d.coverTurn&&!d.artGap.Pending(GetTickCount64()));
        m.track=oldTrack;m.hasTrack=oldHas;m.musicAdaptiveTheme=oldAdaptive;m.showArt=oldShow;
        m.reduceMotion=oldReduce;m.coveMotion=oldMotion;d.SetPage(oldPage);d.SyncMusicTheme();d.SyncCover();
        puts("Now actual WIC artwork handoff: metadata first, rapid skips, confirmed arrival, source change and stop");
        return 0;
    }
    static int PinAppearanceHandoff(Drawer& d) {
        auto& m=d.model;
        const auto saved=m.StyleCode();
        const int follow=m.followSystem,reduce=m.reduceMotion,adaptive=m.musicAdaptiveTheme;
        m.reduceMotion=1;m.musicAdaptiveTheme=0;
        // All six live windows receive the appearance event even with no
        // one-second timer tick; unchanged appearance never re-invalidates.
        m.SetLook(3);m.SetPref(m.customBg,L"CustomBg",0x203040);m.SetAccent(1,0x123456);
        d.SyncThemeNow();
        const wchar_t* titles[]={L"Music",L"Timer",L"Focus",L"Performance",L"Clock",L"Stopwatch"};
        HWND windows[6]{};
        uint64_t before[6]{},after[6]{};
        for(int i=0;i<6;++i) {
            windows[i]=FindWindowW(L"CoveFloatingTool",titles[i]);CHECK(windows[i]);
            UpdateWindow(windows[i]);before[i]=cove::PinRasterCount(i);CHECK(before[i]>0);
        }
        m.SetLook(1);m.SetAccent(1,0xB63D72);
        d.SyncThemeNow();
        for(int i=0;i<6;++i) {
            CHECK(GetUpdateRect(windows[i],nullptr,FALSE));
            UpdateWindow(windows[i]);after[i]=cove::PinRasterCount(i);CHECK(after[i]>before[i]);
        }
        // Repeated synchronization, before the ordinary Tick, remains quiet.
        d.SyncThemeNow();
        for(int i=0;i<6;++i) {
            CHECK(!GetUpdateRect(windows[i],nullptr,FALSE));
            CHECK(cove::PinRasterCount(i)==after[i]);
        }
        m.LoadStyle(saved);m.SetPref(m.followSystem,L"FollowWindows",follow);
        m.reduceMotion=reduce;m.musicAdaptiveTheme=adaptive;d.SyncThemeNow();
        for(HWND h:windows)UpdateWindow(h);
        puts("Appearance events invalidate all six floating widgets before the timer tick; unchanged key stays quiet");
        return 0;
    }
    static int InstantTabs(Drawer& d){
        auto& m=d.model;const int previous=m.coveTransition;
        m.coveTransition=2;
        CHECK(d.opened&&d.page==M::kPgHome&&d.pageDrawn==M::kPgHome);
        m.settingsOpen=true;d.ui.Snap(Ui::Id("set.sheet"),1);
        // Request from the page at the end of a frame, not from a timer.
        m.covePage=M::kPgToday;d.Repaint();d.Frame();
        CHECK(d.page==M::kPgToday&&d.pageT==1&&!d.pageSnapshot&&d.NeedsFrame());
        CHECK(d.ui.Smooth(Ui::Id("set.sheet"),0)==0&&!m.settingsOpen);
        d.Frame();CHECK(d.pageDrawn==M::kPgToday&&d.pageT==1&&!d.pageSnapshot);
        m.coveTransition=previous;
        puts("Instant tab navigation schedules the next frame and clears outgoing sheet");
        return 0;
    }
    // Exercise real window ownership and focus. Never send input or read/write clipboard data.
    static inline UINT accepted=4, calls=0, releases=0;
    static inline bool validInput=true;
    static UINT WINAPI RecordInput(UINT count, LPINPUT events, int size) {
        ++calls;
        validInput=validInput && size==int(sizeof(INPUT));
        if (calls==1) {
            validInput=validInput && count==4 && events[0].ki.wVk==VK_CONTROL && events[1].ki.wVk=='V'
                && events[2].ki.wVk=='V' && events[3].ki.wVk==VK_CONTROL;
            for (UINT i=0;i<count;++i)
                validInput=validInput && events[i].type==INPUT_KEYBOARD &&
                    events[i].ki.dwFlags==(i<2 ? 0u : KEYEVENTF_KEYUP);
            return accepted;
        }
        releases=count;
        for (UINT i=0;i<count;++i)
            validInput=validInput && events[i].ki.dwFlags==KEYEVENTF_KEYUP &&
                events[i].ki.wVk==(i+1==count ? VK_CONTROL : 'V');
        return count;
    }
    static int PasteWindow(Drawer& d) {
        HWND top=CreateWindowExW(WS_EX_TOOLWINDOW,L"STATIC",L"Cove fixture",WS_POPUP|WS_VISIBLE,
            10,10,240,72,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
        CHECK(top);
        auto field=[&](int y) {
            return CreateWindowExW(0,L"EDIT",L"",WS_CHILD|WS_VISIBLE,2,y,230,24,
                top,nullptr,GetModuleHandleW(nullptr),nullptr);
        };
        HWND first=field(2), other=field(34);
        CHECK(first && other);
        SetFocus(first);
        CHECK(GetActiveWindow()==top && Drawer::ShelfFocusedControl(top)==first);
        const auto arm=[&] {
            calls=releases=0;
            d.pasteTo=top;d.pasteFocus=first;d.pasteSequence=41;
        };
        for (accepted=0;accepted<=4;++accepted) {
            arm();
            CHECK(d.FinishShelfPaste(GetActiveWindow(),41,true,RecordInput)==(accepted==4));
            CHECK(validInput && calls==((accepted>0 && accepted<4)?2u:1u));
            CHECK(releases==(accepted==2?2u:(accepted==1 || accepted==3)?1u:0u));
            CHECK(!d.pasteTo && !d.pasteFocus && !d.pasteSequence);
            CHECK(!d.FinishShelfPaste(top,41,true,RecordInput));
        }
        accepted=4;
        arm();SetFocus(other);
        CHECK(Drawer::ShelfFocusedControl(top)==other);
        CHECK(!d.FinishShelfPaste(top,41,true,RecordInput) && calls==0);
        SetFocus(first);
        arm();CHECK(!d.FinishShelfPaste(top,42,true,RecordInput) && calls==0);
        arm();CHECK(!d.FinishShelfPaste(d.hwnd,41,true,RecordInput) && calls==0);
        arm();CHECK(!d.FinishShelfPaste(top,41,false,RecordInput) && calls==0);
        arm();d.pasteSequence=0;
        CHECK(!d.FinishShelfPaste(top,0,true,RecordInput) && calls==0);
        arm();CHECK(DestroyWindow(first));
        CHECK(!d.FinishShelfPaste(top,41,true,RecordInput) && calls==0);
        CHECK(GetWindowTextLengthW(other)==0 && DestroyWindow(top));
        puts("Two Edit controls, focus/sequence/keys, one-shot, blocked and short paste sends passed");
        return 0;
    }
    static int QuickShelfWindow(Drawer& d) {
        auto& m=d.model;
        const auto before=m.shelf.Items().size();
        const int homePos=m.islandPos, homeApp=m.islandAppPos, homeWidth=m.islandWidth, homeAppWidth=m.islandAppWidth;
        const auto oldId=sys::ScreenId(d.mon);
        const int oldPage=d.page, oldKey=m.quickShelfKey;
        const auto oldPlacements=m.monitorIslands;
        const int oldMonitorPlacement=m.monitorPlacement;
        const auto oldNums=sys::nums; const auto oldTexts=sys::texts;
        CHECK(!oldId.empty());
        m.monitorPlacement=1;
        m.SetMonitorIsland(oldId,false,610,230);
        m.SetMonitorIsland(oldId,true,470,850);
        CHECK(m.MonitorWidth(oldId,false)==610 && m.MonitorPosition(oldId,false)==230);
        CHECK(m.MonitorWidth(oldId,true)==470 && m.MonitorPosition(oldId,true)==850);
        m.ClearMonitorIsland(oldId);
        CHECK(m.MonitorWidth(oldId,false)==m.IslandAnchorWidth(false));
        CHECK(m.MonitorPosition(oldId,true)==m.IslandPositionFor(true));
        m.monitorPlacement=oldMonitorPlacement;
        m.monitorIslands=oldPlacements;
        m.quickShelfKey=1;
        const int motion=m.reduceMotion, context=m.contextualIsland, pin=m.pinned;
        const int last=m.lastPage;
        POINT cursor{};CHECK(GetCursorPos(&cursor));
        const auto frame=[&] {
            const auto wait=d.FrameWait();
            if (!wait || WaitForSingleObject(wait,100)==WAIT_OBJECT_0) d.Frame();
        };
        const auto finish=[&] {
            const auto deadline=GetTickCount64()+5000;
            while (d.quickShelfActive && d.NeedsFrame() && GetTickCount64()<deadline) frame();
            return !d.quickShelfActive;
        };
        const auto area=d.work;
        CHECK(SetCursorPos(area.left+(area.right-area.left)/2,area.top+(area.bottom-area.top)/2));
        d.KeyQuickShelf();
        CHECK(d.quickShelfActive && d.opened && d.page==M::kPgShelf);
        const auto footprint=d.Footprint();
        CHECK(footprint.left>=d.work.left && footprint.top>=d.work.top && footprint.right<=d.work.right && footprint.bottom<=d.work.bottom);
        CHECK(m.shelf.Items().size()==before);
        // Render first so normal spring retraction, not a forced restore, owns dismissal.
        for (int i=0;i<12 && d.spring.value<10.f;++i) frame();
        CHECK(d.spring.value>0);
        d.KeyQuickShelf();
        CHECK(!d.opened && finish());
        CHECK(!d.opened && d.page==oldPage && sys::ScreenId(d.mon)==oldId);
        m.reduceMotion=1;
        for (int i=0;i<50;++i) {
            if (i==0 || i==25) {
                m.contextualIsland=i<25?1:0;
                m.pinned=i<25?0:1;
                d.ApplyPlace();
                d.SetPage(M::kPgToday);d.pageSet=true;d.Open();
            }
            const bool automatic=(i%2)==0;
            d.pageAuto=automatic;
            frame();
            CHECK(d.opened && d.pageDrawn==M::kPgToday && d.Pinned()==(i>=25));
            const RECT home=d.Footprint();
            const bool reserved=d.barOn;
            d.KeyQuickShelf();
            CHECK(d.quickShelfActive && d.opened && !d.Pinned() && d.page==M::kPgShelf);
            CHECK(d.barOn==reserved);
            if (i==1) SendMessageW(d.hwnd,WM_DPICHANGED,MAKELONG(144,144),0);
            frame();
            CHECK(d.pageDrawn==M::kPgShelf);
            if (i==2) SendMessageW(d.hwnd,WM_DISPLAYCHANGE,32,0);
            else if (i==3) d.AfterShelfCopy(nullptr,nullptr,0); // successful copy, no eligible paste target
            else if (i%2) SendMessageW(d.hwnd,WM_ACTIVATE,WA_INACTIVE,0);
            else d.KeyQuickShelf();
            CHECK(finish());
            frame();
            const RECT restored=d.Footprint();
            CHECK(d.opened && d.page==M::kPgToday && d.pageDrawn==d.page && d.pageAuto==automatic);
            CHECK(d.Pinned()==(i>=25) && d.barOn==reserved && !d.keys && !d.pasteTo);
            CHECK(sys::ScreenId(d.mon)==oldId && EqualRect(&restored,&home));
            CHECK(m.lastPage==last && !d.quickShelfTarget && !d.quickShelfFocus);
            if (i==24 || i==49) d.Close(false);
        }
        m.reduceMotion=motion;m.contextualIsland=context;m.pinned=pin;
        d.ApplyPlace();d.page=oldPage;
        CHECK(SetCursorPos(cursor.x,cursor.y));
        CHECK(PasteWindow(d)==0);
        CHECK(m.islandPos==homePos && m.islandAppPos==homeApp && m.islandWidth==homeWidth && m.islandAppWidth==homeAppWidth);
        CHECK(m.shelf.Items().size()==before);
        m.quickShelfKey=oldKey; sys::nums=oldNums; sys::texts=oldTexts;
        puts("Quick Shelf natural dismissal, 50 open/pinned restores, monitor overrides, anchor and history passed");
        return 0;
    }
    static void Geometry(const Drawer& d, const RECT& r) {
        printf("Tray geometry: region=%ld,%ld,%ld,%ld page=%d tool=%d opened=%d H=%.1f body=%.1f target=%.1f spring=%.1f sheets=%d/%d/%d/%d/%d news=%d tour=%d alarm=%d side=%d\n",
            r.left,r.top,r.right,r.bottom,d.page,d.model.toolTab,(int)d.opened,d.H,d.bodyHeight,d.spring.target,d.spring.value,
            (int)d.model.settingsOpen,(int)d.model.btOpen,(int)d.model.wifiOpen,(int)d.model.calOpen,(int)d.model.mixerOpen,
            d.newsView,d.tourStep,(int)(d.model.alarms.Ringing()!=nullptr),(int)d.Side());
    }
};
#include "clip_stage_checks.h"
// Real Stage renderer, synthetic red/blue/green albums and no network or playback.
struct StageChecks {
    static std::shared_ptr<const std::vector<uint8_t>> Bitmap(uint8_t red,uint8_t green,uint8_t blue){
        constexpr uint32_t side=16,row=side*3,size=54+side*row;
        auto data=std::make_shared<std::vector<uint8_t>>(size,uint8_t{0});
        auto put=[&](size_t offset,uint32_t value){for(size_t i=0;i<4;++i)(*data)[offset+i]=static_cast<uint8_t>(value>>(8*i));};
        (*data)[0]='B';(*data)[1]='M';put(2,size);put(10,54);put(14,40);put(18,side);put(22,side);
        (*data)[26]=1;(*data)[28]=24;put(34,size-54);
        for(size_t i=54;i<data->size();i+=3){(*data)[i]=blue;(*data)[i+1]=green;(*data)[i+2]=red;}
        return data;
    }
    static int CoverTransition(M& m){
        const auto savedTrack=m.track;const bool savedHas=m.hasTrack;
        const int savedReduce=m.reduceMotion,savedMotion=m.coveMotion,savedVinyl=m.stageVinyl,savedArt=m.stageArt,savedLyrics=m.fullLyrics,savedAwake=m.stageAwake,savedContrast=m.a11yContrast;
        m.reduceMotion=0;m.coveMotion=0;m.stageVinyl=0;m.stageArt=1;m.fullLyrics=0;m.stageAwake=0;m.a11yContrast=M::kContrastOff;
        m.hasTrack=true;m.track={};m.track.status=sys::Playback::Paused;m.track.sourceId=L"source-a";
        m.track.recordingId=101;m.track.title=L"Red";m.track.coverId=701;m.track.cover=Bitmap(220,40,40);
        {
            Stage stage(m,MonitorFromPoint({0,0},MONITOR_DEFAULTTOPRIMARY),false);
            CHECK(stage.Ok());
            auto base=Theme::From(Seed{});
            stage.Frame(base);
            CHECK(!stage.Done()&&stage.cover&&stage.coverBlur&&stage.coverArt&&stage.artSeeded);
            auto firstBlur=stage.coverBlur.Get();
            auto firstFace=stage.cover.Get();
            CHECK(stage.coverMotion.phase==1.f&&!stage.priorCover);
            m.track.recordingId=102;m.track.title=L"Blue";m.track.coverId=702;m.track.cover=Bitmap(20,70,225);
            stage.SyncCover(1.f/60.f);
            CHECK(stage.coverId==702&&stage.cover&&stage.priorCover.Get()==firstFace&&stage.priorArt&&stage.priorBlur.Get()==firstBlur&&stage.coverMotion.phase==0.f);
            for(int i=0;i<4;++i)stage.SyncCover(.03f);
            CHECK(stage.coverMotion.Blend()>0.f&&stage.coverMotion.phase<1.f);
            stage.Frame(base);CHECK(!stage.Done());
            // Rapid skip before halfway retains only the dominant outgoing image bundle.
            m.track.recordingId=103;m.track.title=L"Green";m.track.coverId=703;m.track.cover=Bitmap(40,210,70);
            stage.SyncCover(.016f);
            CHECK(stage.coverId==703&&stage.priorCover.Get()==firstFace&&stage.priorArt&&stage.priorBlur.Get()==firstBlur&&stage.coverMotion.phase==0.f);
            for(int i=0;i<26;++i)stage.SyncCover(.03f);
            CHECK(stage.coverMotion.phase==1.f&&!stage.priorCover&&!stage.priorBlur&&!stage.priorArt);
            // Same recording art update can retain its own identifiable artwork.
            auto green=stage.cover.Get();
            m.track.coverId=704;m.track.cover=Bitmap(20,195,75);
            stage.SyncCover(.016f);
            CHECK(stage.coverMotion.phase==0.f&&stage.priorCover.Get()==green&&stage.priorArt);
            // New metadata leaves current art empty, while the explicitly outgoing face remains bounded.
            m.track.recordingId=104;m.track.title=L"No art";m.track.coverId=0;m.track.cover.reset();
            stage.SyncCover(.016f);
            CHECK(!stage.cover&&!stage.coverArt&&stage.priorCover&&stage.priorArt&&stage.priorBlur&&stage.coverGap.Pending(GetTickCount64()));
            for(int i=0;i<4;++i)stage.SyncCover(.03f);
            m.track.coverId=705;m.track.cover=Bitmap(210,210,30);
            stage.SyncCover(.016f);
            CHECK(stage.cover&&stage.coverMotion.phase==0.f&&stage.priorCover&&stage.priorArt);
            // Pending failure expires: no old artwork survives the gap.
            m.track.recordingId=105;m.track.coverId=0;m.track.cover.reset();
            stage.SyncCover(.016f);
            CHECK(stage.priorCover&&stage.coverGap.Pending(GetTickCount64()));
            Sleep(static_cast<DWORD>(cove::MediaArtGap::WaitMs+15));
            stage.SyncCover(.016f);
            CHECK(!stage.cover&&!stage.priorCover&&!stage.priorBlur&&!stage.artSeeded);
            // Source changes (even with reused recording numbers) clear all prior art.
            m.track.sourceId=L"source-b";m.track.coverId=706;m.track.cover=Bitmap(40,210,200);
            stage.SyncCover(.016f);
            CHECK(stage.cover&&stage.coverSource==L"source-b"&&!stage.priorCover&&!stage.priorBlur&&!stage.priorArt&&!stage.lookSet);
            // An explicit stop must purge even when metadata/source remains populated.
            m.track.status=sys::Playback::Stopped;stage.SyncCover(.016f);
            CHECK(!stage.cover&&!stage.coverBlur&&!stage.coverArt&&!stage.priorCover&&!stage.priorBlur&&!stage.priorArt&&stage.coverMotion.phase==1.f);
            m.track.status=sys::Playback::Paused;m.track.coverId=707;m.track.cover=Bitmap(30,170,220);
            stage.SyncCover(.016f);
            CHECK(stage.cover&&stage.coverMotion.phase==1.f); // first cover after stop has no outgoing face
            m.reduceMotion=1;stage.SyncCover(.016f);
            CHECK(stage.coverMotion.phase==1.f&&!stage.priorCover&&!stage.priorBlur&&!stage.priorArt);
            stage.Frame(base);
            CHECK(!stage.Done()&&stage.lookT==1.f);
        }
        m.track=savedTrack;m.hasTrack=savedHas;m.reduceMotion=savedReduce;m.coveMotion=savedMotion;m.stageVinyl=savedVinyl;m.stageArt=savedArt;m.fullLyrics=savedLyrics;m.stageAwake=savedAwake;m.a11yContrast=savedContrast;
        puts("Stage album turn: recording/source ownership, bounded prior blur, delayed art, stop and reduced motion passed");
        return 0;
    }
};

int Exercise(bool live) {
    using namespace cove;
    CHECK(DailyStorageChecks()==0);
    CHECK(ClipStageChecks()==0);
    CHECK(ExactMinutes(L"17",1440)==17);
    CHECK(NormalizeIslandWidgets(-1)==3 && NormalizeIslandWidgets(255)==3 && NormalizeIslandWidgets(0)==0);
    CHECK(ToggleIslandWidget(3,2)==3 && ToggleIslandWidget(3,0)==2 && ToggleIslandWidget(2,4)==18);
    for(int mask=0;mask<256;++mask){
        int v=NormalizeIslandWidgets(mask), count=0;
        for(int i=0;i<kIslandWidgetCount;++i)if(v&(1<<i))++count;
        CHECK(count<=2 && (v&mask)==v);
        CHECK(NormalizeIslandWidgets(v)==v);
    }
    using IslandModel=Model;
    const auto clean=IslandModel::CleanIslandItems({IslandModel::kDClock,IslandModel::kDClock,-8,IslandModel::kDDueTask,IslandModel::kDStatus,999});
    CHECK(clean.size()==3 && clean[1]==IslandModel::kDDueTask && clean[2]==IslandModel::kDStatus);
    CHECK(IslandModel::CleanIslandItems({-1,999})==std::vector<int>{IslandModel::kDClock});
    puts("Island widget selection, limit and persisted mask checks passed");
    CHECK(ExactMinutes(L"181",180)==0 && ExactMinutes(L"90s",180)==0);
    CHECK(ExactMinutes(L"1h 7m",180)==67 && ExactMinutes(L"0",60)==0);
    // Fixed-step stress: no target crossing, no reset on reversal, exact settle.
    for(int cycle=0;cycle<100;++cycle){
        anim::Spring motion;motion.value=38.f;motion.target=372.f;motion.stiff=900.f;motion.damp=1.f;
        for(int tick=0;tick<1+cycle%18;++tick){motion.StepBounded(1.f/60.f);CHECK(motion.value>=38.f&&motion.value<=372.f);}
        const float retarget=motion.value;
        motion.target=38.f;CHECK(motion.value==retarget);
        motion.stiff=1150.f;
        for(int tick=0;tick<120;++tick){motion.StepBounded(1.f/60.f);CHECK(motion.value>=38.f&&motion.value<=372.f);}
        CHECK(motion.value==38.f&&motion.vel==0.f);
        motion.target=372.f;motion.stiff=900.f;
        for(int tick=0;tick<120;++tick)motion.StepBounded(1.f/60.f);
        CHECK(motion.value==372.f);
    }
    puts("100 bounded reversible transition cycles passed");
    CHECK(anim::ShelfDropMotion(0,0,false,false).alpha==0);
    CHECK(anim::ShelfDropMotion(180,0,false,false).alpha==1);
    CHECK(anim::ShelfDropMotion(180,0,true,false).alpha==1);
    CHECK(anim::ShelfDropMotion(180,140,true,false).alpha==1);
    CHECK(anim::ShelfDropMotion(180,480,true,false).alpha==0);
    CHECK(anim::ShelfDropMotion(180,180,false,false,true).alpha==0);
    CHECK(anim::ShelfDropMotion(0,0,false,true).alpha==1&&anim::ShelfDropMotion(180,0,true,true).alpha==0);
    float prior=1;
    for(int ms=140;ms<=480;ms+=10){const auto state=anim::ShelfDropMotion(180,(float)ms,true,false);CHECK(state.alpha<=prior&&state.alpha>=0);prior=state.alpha;}
    puts("Shelf entry, success hold, cancellation and reduced-motion envelope passed");
    for(float width:{360.f,420.f,520.f}){
        float prev=width;
        for(int h=38;h<=412;++h){
            float next=DrawerSpan(width,700,412,(float)h,38);
            CHECK(next>=prev && next<=700.f);prev=next;
        }
        CHECK(prev==700.f);
    }
    for(float dpi : {1.f,1.25f,1.75f,2.f}) for(int lo : {-2560,0,1920}) {
        int hi=lo+2560;
        for(int pos : {0,150,500,850,1000}) {
            float center=IslandCenter(lo,hi,420,pos,dpi);
            int width=(int)std::lround(420*dpi);
            int left=SurfaceLeft(lo,hi,width,center);
            CHECK(left>=lo && left+width<=hi);
            CHECK(std::abs(left+width/2.f-center)<=1.f);
            int tray=(int)std::lround(700*dpi);
            int trayLeft=SurfaceLeft(lo,hi,tray,center);
            CHECK(trayLeft>=lo && trayLeft+tray<=hi && center>=trayLeft && center<=trayLeft+tray);
        }
    }
    CHECK(!IslandFloats(false,9.f) && IslandFloats(true,9.f));
    CHECK(!IslandFloats(true,5.f) && IslandFloats(false,12.f));
    puts("DPI, signed monitor origins and attach/detach hysteresis passed");
    // Use the real parser on a disposable config; malformed edits must not
    // silently change the last valid setting or expose raw values in logs.
    const auto iniPath = std::filesystem::path(verification::root) / L"config-input-test.ini";
    {
        std::ofstream ini(iniPath, std::ios::binary);
        CHECK(ini.good());
        ini << "PanelWidth = 1200\nPanelWidth = 2400px\n"
               "HoverDelayMs = 215\nHoverDelayMs = nan\n"
               "CloseDelayMs = 500.0\n"
               "Hotkey = Ctrl+F9\nHotkey = Win+F1garbage\nHotkey = Ctrl+A+B\n"
               "Theme = #010203\nTheme = wallpaper\nTheme = #-00000\n"
               "PrivateTestKey = private-test-value\n";
        CHECK(ini.good());
    }
    const auto parsed = Config::Load(iniPath.wstring());
    CHECK(parsed.panW == 1200 && parsed.hoverMs == 215 && parsed.closeMs == 500);
    CHECK(parsed.hotMods == MOD_CONTROL && parsed.hotKey == VK_F9);
    CHECK(parsed.wallTheme && std::abs(parsed.themeCol.r - 1.0f / 255.0f) < 0.0001f);
    CHECK(parsed.warns.size() == 6);
    for (const auto& warning : parsed.warns) {
        CHECK(warning.find(L"line ") != std::wstring::npos);
        CHECK(warning.find(L"F1garbage") == std::wstring::npos);
        CHECK(warning.find(L"private-test-value") == std::wstring::npos);
        CHECK(warning.find(L"PrivateTestKey") == std::wstring::npos);
    }
    const auto validPath = std::filesystem::path(verification::root) / L"config-valid-test.ini";
    {
        std::ofstream ini(validPath, std::ios::binary);
        CHECK(ini.good());
        ini << "PanelWidth = 5000\nHoverDelayMs = 70.0\nHotkey = off\nTheme = #aBcD12\n";
    }
    const auto valid = Config::Load(validPath.wstring());
    CHECK(valid.panW == 3000 && valid.hoverMs == 70 && valid.hotKey == 0 && valid.hotMods == 0);
    CHECK(!valid.wallTheme && valid.warns.empty());
    CHECK(std::abs(valid.themeCol.r - 171.0f / 255.0f) < 0.0001f);
    puts("Config malformed-input, valid-input and sanitized-warning checks passed");
    CHECK(Parse(L" Volume 0% ").value == 0 && Parse(L"volume 0").kind == Kind::Volume);
    CHECK(Parse(L"Volume 101").kind == Kind::Invalid);
    CHECK(Parse(L"volume 5%%").kind == Kind::Invalid);
    CHECK(Parse(L"volume 100").value == 100);
    CHECK(Parse(L"brightness 0%").kind == Kind::Brightness && Parse(L"brightness 60").value == 60);
    CHECK(Parse(L"brightness -1").kind == Kind::Invalid && Parse(L"brightness 101").kind == Kind::Invalid);
    CHECK(Parse(L"note  Project ideas").kind == Kind::Note && Parse(L"note  Project ideas").text == L"Project ideas");
    CHECK(Parse(L"timer 1 2").kind == Kind::Invalid);
    CHECK(Parse(L"timer 24:00:00").value == 86400);
    CHECK(Parse(L"timer 24:00:01").kind == Kind::Invalid);
    CHECK(Parse(L"timer 1h 30m").value == 5400);
    CHECK(Parse(L"focus 12s").kind == Kind::Invalid);
    CHECK(Parse(L"focus 180m").value == 10800);
    CHECK(Parse(L"task   Mixed Case").text == L"Mixed Case");
    CHECK(Parse(L"(18 + 2) / 5").text == L"4");
    CHECK(Parse(L"18% of 4500").text == L"810");
    CHECK(Parse(L"2.54 cm to in").text == L"1");
    CHECK(Parse(L"32 f to c").text == L"0");
    CHECK(Parse(L"1 lb to m").kind == Kind::Invalid);
    CHECK(Parse(L"10/0").kind == Kind::Invalid);
    CHECK(Parse(L"30 percent").kind == Kind::Invalid);
    CHECK(Parse(L"1.2.3").kind == Kind::Invalid);
    CHECK(Parse(L"1+2*3").text == L"7");
    CHECK(Parse(L"-1.25 * 4").text == L"-5");
    Trigger trig;
    CHECK(!trig.Edge(false) && trig.Edge(true) && !trig.Edge(true) && !trig.Edge(false) && trig.Edge(true));
    sys::SaveNum(L"Cove.Scene.3", 17); // Studio quiets Cove for the duration of a timer.
    Config cfg;
    sys::SaveNum(L"CoveContextualIsland", 0); // imported older mixed-layout preference
    sys::SaveNum(L"CovePeekMs", 0); // earlier instant-hover preference must not leak
    sys::SaveNum(L"CoveDashboardView",1); // old "saved tiles" view must never reopen
    sys::SaveNum(L"CoveCompactDrop",1); // verify saved opt-in survives construction
    sys::SaveText(L"PageOrder", L"home,today,shelf,controls,classic,scenes,find,tools");
    sys::SaveNum(L"CoveInitialTab",2);
    sys::SaveNum(L"Layout",M::kLayVertical); // imported retired drawer layout
    sys::SaveNum(L"CoveAppIcon",app_icon::kWhite);
    auto model = std::make_unique<M>(cfg);
    auto &m = *model;
    CHECK(m.appIcon==app_icon::kWhite&&app_icon::Preferred()==app_icon::kWhite);
    // The groups are embedded in the production .res, not files adjacent to
    // the test executable. Verify representative small/large/native DPI frames.
    for(int resource:{IDI_COVE_APP_BLACK,IDI_COVE_APP_WHITE,IDI_COVE_TRAY_DARK_TASKBAR,IDI_COVE_TRAY_LIGHT_TASKBAR}){
        CHECK(FindResourceW(nullptr,MAKEINTRESOURCEW(resource),RT_GROUP_ICON));
        for(int size:{16,24,32,48,256}){
            auto icon=app_icon::Cache().Get(resource,size,size);CHECK(icon);
            ICONINFO info{};CHECK(GetIconInfo(icon,&info));
            BITMAP bmp{};const bool dimensions=info.hbmColor&&
                GetObjectW(info.hbmColor,static_cast<int>(sizeof(bmp)),&bmp)==static_cast<int>(sizeof(bmp))&&bmp.bmWidth==size&&bmp.bmHeight==size;
            if(info.hbmColor)DeleteObject(info.hbmColor);
            if(info.hbmMask)DeleteObject(info.hbmMask);
            CHECK(dimensions);
        }
    }
    const auto priorIconSet=m.setNow;m.setNow=1;
    m.SetPref(m.appIcon,L"CoveAppIcon",app_icon::kBlack);
    CHECK(sys::ReadNum(L"CoveAppIcon",-1)==app_icon::kBlack&&sys::ReadNum(L"CoveAppIconApps",-1)==-1);
    m.setNow=priorIconSet;
    CHECK(app_icon::Preferred()==app_icon::kBlack);
    puts("Four native icon groups loaded at five dimensions; icon preference is global");
    CHECK(m.layout==M::kLayHorizontal&&sys::ReadNum(L"Layout", -1)==M::kLayHorizontal);
    CHECK(m.initialTab==2&&m.OpenPage()==M::kPgShelf); // actual persisted read at Model construction
    m.SetPref(m.initialTab,L"CoveInitialTab",0);
    CHECK(m.compactDrop && sys::ReadNum(L"CoveDashboardView",0)==1);
    m.SetPref(m.compactDrop,L"CoveCompactDrop",0);
    CHECK(!m.compactDrop && sys::ReadNum(L"CoveCompactDrop",1)==0);
    CHECK(IslandChecks::Run(m) == 0);
    auto contrast = [](Color a, Color b) {
        float x = theme::Luma(a), y = theme::Luma(b);
        return (std::max(x,y) + .05f) / (std::min(x,y) + .05f);
    };
    for (int look : {0, 1, 3}) {
        Seed seed = theme::FromCol(Color::Rgb(0x5B8CFF));
        seed.look = look;
        seed.bg = 0x0B0B0D;
        Theme palette = Theme::From(seed);
        for (auto surface : {palette.bg, palette.card})
            for (auto ink : {palette.text, palette.textDim, palette.textLow, palette.accentHi})
                CHECK(contrast(surface, ink) >= 4.5f);
        CHECK(contrast(palette.accent, palette.onAccent) >= 4.5f);
    }
    CHECK(m.pages == M::DefaultPages() && m.pages.size() == 6);
    CHECK(m.SlotOf(M::kPgTools) < 0 && m.SlotOf(M::kPgLaunch) < 0 && m.SlotOf(M::kPgFind) < 0);
    CHECK(m.HoverDwell(0) == M::kCoveHoverFloor && M::kCoveHoverDefault == 400 && m.peekDelay == M::kCoveHoverDefault);
    CHECK(sys::ReadNum(L"CoveContextualIsland", 1) == 0 && sys::ReadNum(L"CovePeekMs", 1) == 0);
    int manual = m.look;
    m.followSystem = 1;
    m.systemLook = 1;
    CHECK(m.Look() == 1 || m.HighContrast());
    m.systemLook = 0;
    CHECK(m.Look() == 0);
    m.systemLook = -1;
    CHECK(m.Look() == manual || m.HighContrast());
    m.SetLook(manual);
    CHECK(!m.followSystem);
    auto originalStyle = m.StyleCode();
    CHECK(!m.LoadStyle(originalStyle + L"-1") && !m.LoadStyle(L"cove1-9999999999999"));
    CHECK(m.StyleCode() == originalStyle);
    CHECK(m.LoadStyle(L"cove1-3-123456-1-12000-90-60-0-1-1") && m.customBg == 123456 && m.textFace == 1);
    CHECK(m.LoadStyle(originalStyle) && m.StyleCode() == originalStyle);
    const auto savedAppearancePrefs=sys::nums;
    const int previousFollow=m.followSystem, previousTint=m.glassTint;
    m.BeginAppearancePreview();
    m.PreviewAppearance(2,0x344859,0xA4D8F8);m.appearancePicked=4;
    CHECK(m.look==2&&m.glassTint==0x344859&&m.accentHex==0xA4D8F8&&sys::nums==savedAppearancePrefs);
    m.PreviewAppearance(3,0x142130,0x83CFFF);m.appearancePicked=1;
    CHECK(m.look==3&&m.customBg==0x142130&&m.glassTint==previousTint&&sys::nums==savedAppearancePrefs);
    m.RestoreAppearancePreview();
    CHECK(m.settingsThemes&&m.appearancePicked<0&&m.StyleCode()==originalStyle&&m.followSystem==previousFollow);
    m.PreviewAppearance(1,0xF7F7F9,0x2F63E0);m.appearancePicked=5;
    m.CloseSettings(); // closing a live preview must not write anything
    CHECK(!m.settingsThemes&&m.StyleCode()==originalStyle&&sys::nums==savedAppearancePrefs);
    m.BeginAppearancePreview();m.PreviewAppearance(3,0x142130,0x83CFFF);m.appearancePicked=1;m.EndAppearancePreview(true);
    CHECK(!m.settingsThemes&&m.look==3&&m.customBg==0x142130&&m.accentHex==0x83CFFF);
    CHECK(sys::ReadNum(L"Appearance",-1)==3&&sys::ReadNum(L"CustomBg",-1)==0x142130);
    CHECK(m.LoadStyle(originalStyle)&&m.StyleCode()==originalStyle);
    puts("Appearance preview, revert, close-cancel and commit checks passed");
    CHECK(cfg.hotKey == 'C' && cfg.hotMods == (MOD_WIN | MOD_ALT));
    CHECK(!m.shelfCapture && !cfg.publicIp && !cfg.weather);
    CHECK(!m.fullLyrics && !m.mediaLyrics && !m.PillLyrics());
    {
        StagePrefs pref;
        sys::LyricLine line;
        line.text=L"क";line.said=L"ka";line.meant=L"fixture";
        CHECK(pref.SecondFor(true,true)==StagePrefs::kSecondSaid && pref.SingleLine(line)==line.said);
        pref.second=StagePrefs::kSecondOff;
        CHECK(pref.SingleLine(line)==line.text);
        pref.second=StagePrefs::kSecondMeant;
        CHECK(pref.SingleLine(line)==line.meant);
        pref.second=StagePrefs::kSecondSaid;line.said.clear();
        CHECK(pref.SingleLine(line)==line.text);
        pref.second=StagePrefs::kSecondAuto;
        CHECK(pref.SecondFor(false,true)==StagePrefs::kSecondOff && pref.SingleLine(line)==line.text);
    }
    CHECK(!m.CaptureEnabled()&&!m.GameEnabled());
    m.captureModule=m.gameModule=1; CHECK(m.CaptureEnabled()&&m.GameEnabled());m.captureModule=m.gameModule=0;
    m.islandCustom=1;m.islandDeskItems={M::kDClock,M::kDDueTask};m.islandAppItems={M::kDDate,M::kDLyrics};
    CHECK(m.IslandLayout(false)[1]==M::kDDueTask && m.IslandLayout(true)[1]==M::kDLyrics && m.PillLyrics());
    m.islandCustom=0;m.islandDeskItems.clear();m.islandAppItems.clear();
    m.islandLyrics=1;CHECK(m.PillLyrics());m.islandLyrics=0;
    CHECK(m.OpenPage() == M::kPgHome);
    m.StartTimer(1);
    m.AdvanceCountdown(GetTickCount64()+2000);
    CHECK(m.TimerDone() && !m.TimerDone() && m.timerCompletedAt);
    m.StopTimer();CHECK(!m.timerCompletedAt);
    m.StartFocus(1,1);m.SkipFocus();m.AdvanceFocus(m.focusEnd);
    CHECK(m.focusBreak && !m.focusCompletedAt);
    m.AdvanceFocus(m.focusEnd);CHECK(!m.focusBreak && !m.focusCompletedAt);
    m.AdvanceFocus(m.focusEnd);CHECK(m.focusBreak && m.focusCompletedAt);
    m.StopFocus();CHECK(!m.focusCompletedAt);m.focusEvent=0;
    m.StartTimer(125);
    m.timerOn = false;
    m.RestoreTimer();
    CHECK(m.timerOn && !m.timerPaused && m.TimerLeft() <= 125 && m.TimerLeft() > 123);
    m.TimerPause(true);
    m.ExtendTimer();
    auto remaining = m.timerHeld;
    m.timerOn = m.timerPaused = false;
    m.RestoreTimer();
    CHECK(m.timerOn && m.timerPaused && m.timerHeld == remaining && m.TimerSeconds() == 185);
    m.StopTimer();
    CHECK(sys::ReadText(L"Cove.Countdown").empty());
    sys::SaveText(L"Cove.Countdown", L"R9999999999/1000");
    m.RestoreTimer();
    CHECK(!m.timerOn);
    sys::SaveText(L"Cove.Countdown",L"R1000/1");
    m.RestoreTimer();CHECK(!m.timerCompletedAt && !m.timerOn);
    sys::SaveText(L"Cove.Countdown", L"");
    m.todos.push_back({L"First", false, 20280229});
    m.field = M::kFieldRenameTodo;
    m.renameTodo = 0;
    m.fieldEdit = L"  Updated  ";
    m.CommitField();
    CHECK(m.todos.size() == 1 && m.todos[0].text == L"Updated" && m.todos[0].due == 20280229);
    m.todos.clear();
    CHECK(m.LiveCount() == 0);
    CHECK(M::TodoAddDays(20240228, 1) == 20240229);
    m.fieldEdit = L"timer 25m";
    Submit(m);
    CHECK(m.timerOn && m.TimerSeconds() == 1500);
    m.TimerPause(true);
    m.ExtendTimer();
    CHECK(m.timerPaused && m.TimerSeconds() == 1560);
    m.fieldEdit = L"note Project ideas";
    Submit(m);
    CHECK(m.covePage == M::kPgHome && m.nowNotes && m.shelf.Items().size() == 1);
    CHECK(m.shelf.Items().front().text == L"Project ideas" && m.shelf.Items().front().QuickNote() && !m.shelf.Keep());
    const auto noteId=m.shelf.Items().front().id;
    CHECK(!m.shelf.AddText(L"   ") && m.shelf.AddText(L"Project ideas"));
    CHECK(m.shelf.Items().size() == 2 && !m.shelf.Items().front().QuickNote() && m.shelf.Items().front().id!=noteId);
    CHECK(m.shelf.Find(noteId)&&m.shelf.Find(noteId)->count==1);
    m.shelf.Remove(m.shelf.Items().front().id, false);
    m.shelf.Remove(noteId,false);m.nowNotes=false;
    m.covePage = -1;
    m.fieldEdit = L"brightness 60";
    m.brightPct = -1;
    Submit(m);
    CHECK(m.brightPct == -1 && m.coveMessage.find(L"unavailable") != std::wstring::npos);
    m.coveMessage.clear();
    m.fieldEdit = L"task Review prototype";
    Submit(m);
    CHECK(!m.todos.empty() && m.todos.back().text == L"Review prototype");
    m.fieldEdit = L"task Send notes";
    Submit(m);
    m.fieldEdit = L"performance";
    Submit(m);
    CHECK(m.covePage == M::kPgSystem);
    m.covePage = -1;
    m.quiet = 0;
    m.StartTimer(60);Tick(m);CHECK(m.timerOn&&!m.focusOn);m.StopTimer();Tick(m);
    StartScene(m, 0);
    CHECK(m.quiet && m.focusOn);
    Leave(m);
    CHECK(!m.quiet && !m.focusOn);
    m.StartFocus(15, 3);
    m.quiet = 1;
    StartScene(m, 0);
    Leave(m);
    CHECK(m.focusOn && m.focusMin == 15 && m.quiet);
    m.StopFocus();
    m.quiet = 0;
    StartScene(m, 0);
    m.StartFocus(20, 5);
    Leave(m);
    CHECK(m.focusOn && m.focusMin == 20);
    m.StopFocus();
    m.StopTimer();
    m.quiet = 0;
    m.fieldEdit = L"deep work";
    Submit(m);
    CHECK(m.covePage == M::kPgScenes && m.focusOn && m.quiet);
    m.quiet = 0;
    Tick(m);
    m.quiet = 1;
    m.fieldEdit = L"end scene";
    Submit(m);
    CHECK(!m.focusOn && m.quiet);
    m.quiet = 0;
    m.covePage = -1;
    m.StartTimer(60);
    Tick(m);
    CHECK(m.quiet);
    Leave(m);
    Tick(m);
    CHECK(!m.quiet);
    m.StopTimer();
    Tick(m);
    m.StartTimer(60);
    Tick(m);
    CHECK(m.quiet);
    m.StopTimer();
    Tick(m);
    CHECK(!m.quiet);
    m.coveMessage.clear();
    m.vol = .64f;
    for (int id : m.pages) {
        CHECK(Render(m, id, 900, 412) == 0);
        CHECK(Render(m, id, 400, 730) == 0);
    }
    for (int group = 0; group < 6; ++group) {
        m.settingsGroup = group;
        auto name = L"Settings-" + std::to_wstring(group);
        CHECK(Render(m, -1, 900, 412, name.c_str()) == 0);
        CHECK(Render(m, -1, 400, 600, name.c_str()) == 0);
    }
    m.BeginAppearancePreview();
    CHECK(Render(m,-1,760,420,L"SettingsThemes",175)==0);
    CHECK(Render(m,-1,400,600,L"SettingsThemesNarrow",200)==0);
    CHECK(Render(m,-1,320,600,L"SettingsThemesCompact",150)==0);
    CHECK(Render(m,-1,760,420,L"SettingsThemesSelection",175,false,Ui::Id("cv.palette",4))==0);
    CHECK(m.look==2&&m.appearancePicked==4);
    CHECK(Render(m,-1,400,600,L"SettingsThemesPreview",200)==0);
    CHECK(m.look==2 && m.appearancePicked==4 && m.settingsThemes);
    CHECK(Render(m,-1,760,420,L"SettingsThemesRevert",175,false,Ui::Id("cq.button",90))==0);
    CHECK(m.appearancePicked<0);
    m.EndAppearancePreview(false);
    m.settingsGroup=3;
    m.settingsFeatureBand=1;CHECK(Render(m,-1,900,412,L"SettingsMedia",175)==0);
    m.settingsFeatureBand=2;CHECK(Render(m,-1,900,412,L"SettingsModules",175)==0);
    CHECK(Render(m,-1,400,600,L"SettingsModulesNarrow",175)==0);
    m.settingsFeatureBand=0;
    CHECK(SettingsCardsChecks(m)==0);
    m.settingsGroup = 0;
    m.detailSettings=m.changedOnly=false;
    m.setQuery=L"App icon";m.setPick=true;
    CHECK(Render(m,-1,720,412,L"SearchAppIcon")==0);
    CHECK(!m.detailSettings&&m.settingsGroup==0&&m.setQuery.empty());
    CHECK(Render(m,-1,400,600,L"AppearanceWhiteAppIcon",200,false,Ui::Id("cq.appicon.pick",1))==0);
    CHECK(m.appIcon==app_icon::kWhite&&app_icon::Preferred()==app_icon::kWhite&&sys::ReadNum(L"CoveAppIcon",-1)==app_icon::kWhite);
    CHECK(Render(m,-1,400,600,L"AppearanceBlackAppIcon",200,false,Ui::Id("cq.appicon.pick",0))==0);
    CHECK(m.appIcon==app_icon::kBlack&&app_icon::Preferred()==app_icon::kBlack&&sys::ReadNum(L"CoveAppIcon",-1)==app_icon::kBlack);
    m.settingsUndoSlot=-1;
    puts("Appearance Black/White icon choice and search entry point passed");
    m.setQuery = L"Weather";
    m.setPick = true;
    CHECK(Render(m, -1, 900, 412, L"SearchSettings") == 0);
    CHECK(m.detailSettings && m.setQuery.empty());
    m.detailSettings = false;
    m.setQuery = L"spring";
    m.setPick = true;
    CHECK(Render(m, -1, 720, 412, L"SearchMotion") == 0);
    CHECK(!m.detailSettings && m.settingsGroup == 2 && m.setQuery.empty());
    m.setQuery=L"Compact Shelf drop";m.setPick=true;
    CHECK(Render(m,-1,900,412,L"SearchCompactDrop")==0);
    CHECK(!m.detailSettings && m.settingsGroup==3 && m.settingsFeatureBand==2 && m.setQuery.empty());
    m.setQuery=L"Island lyric size";m.setPick=true;
    CHECK(Render(m,-1,900,412,L"SearchIslandLyrics")==0);
    CHECK(!m.detailSettings && m.settingsGroup==3 && m.settingsFeatureBand==1 && m.setQuery.empty());
    m.setQuery=L"Music adaptive theme";m.setPick=true;
    CHECK(Render(m,-1,900,412,L"SearchMusicAdaptive")==0);
    CHECK(!m.detailSettings && m.settingsGroup==3 && m.settingsFeatureBand==1 && m.setQuery.empty());
    m.setQuery=L"Initial tab";m.setPick=true;
    CHECK(Render(m,-1,900,412,L"SearchInitialTab")==0);
    CHECK(!m.detailSettings && m.settingsGroup==1 && m.setQuery.empty());
    const int priorInitial=m.initialTab;
    const auto priorInitialNumbers=sys::nums;
    m.initialTab=0;
    CHECK(Render(m,-1,400,600,L"SettingsInitialTab",200,false,Ui::Id("cq.button",163))==0);
    CHECK(m.initialTab==1 && sys::ReadNum(L"CoveInitialTab",-1)==1);
    CHECK(Render(m,-1,400,600,L"SettingsInitialTabSelected",200)==0);
    CHECK(Render(m,-1,400,600,L"SettingsInitialTabReset",200,false,Ui::Id("cq.reset",31))==0);
    CHECK(m.initialTab==0 && sys::ReadNum(L"CoveInitialTab",-1)==0);
    m.initialTab=priorInitial;sys::nums=priorInitialNumbers;m.settingsUndoSlot=-1;
    m.setQuery=L"Find shortcut";m.setPick=true;
    CHECK(Render(m,-1,900,412,L"SearchFindShortcut")==0);
    CHECK(!m.detailSettings&&m.settingsGroup==4&&m.setQuery.empty());
    m.findRegistered=true;
    CHECK(Render(m,-1,400,680,L"FindShortcut",150)==0);
    m.findRegistered=false;
    CHECK(Render(m,-1,400,680,L"FindShortcutClash",150)==0);
    puts("Feature-specific search and contextual settings action checks passed");
    m.settingsFeatureBand=0;m.settingsGroup = 0;
    CHECK(Render(m, M::kPgHome, 640, 340, L"Rest") == 0);
    for (int i=0;i<60;++i){m.cpuHist.Push(.32f+.16f*std::sin(i*.18f));m.ramHist.Push(.56f+.03f*std::cos(i*.15f));m.downHist.Push(1048576.f);m.upHist.Push(524288.f);}
    m.net.online=true;m.net.ssid=L"Test network";
    CHECK(DashboardClickChecks(m)==0);
    CHECK(DashboardWorkspaceChecks(m)==0);
    CHECK(WidgetBoardScrollChecks(m)==0);
    CHECK(WidgetDetailMorphChecks(m)==0);
    CHECK(WidgetStudioMaterialChecks(m)==0);
    CHECK(sys::ReadNum(L"CoveDashboardView",0)==1); // retained untouched for rollback, not a reachable view
    puts("Legacy Dashboard preference ignored and preserved");
    CHECK(Render(m, M::kPgClassic, 900, 412, L"DashboardReview") == 0);
    CHECK(Render(m, M::kPgClassic, 900, 338, L"DashboardProductCompact") == 0);
    m.StartTimer(90);
    CHECK(Render(m, M::kPgClassic, 900, 412, L"DashboardSession") == 0);
    m.sideNav=1;
    CHECK(Render(m,M::kPgClassic,900,412,L"DashboardSideNav")==0);
    CHECK(Render(m,M::kPgControls,900,412,L"ControlsSideNav")==0);
    CHECK(HeaderMotionChecks(m)==0);
    CHECK(Render(m,M::kPgToday,400,680,L"SideNavFallback")==0);
    m.sideNav=0;m.StopTimer();
    CHECK(Render(m, M::kPgClassic, 400, 660, L"DashboardNarrow") == 0);
    m.dashboardExtras=3;m.dashboardInsights=true;
    const auto insightAt=GetTickCount64();
    m.dashboardLeaders={L"Long synthetic process group for layout",L"Fixture B",.123,1500ull*1048576,insightAt,true,true};
    m.dashboardAttention.storage.Observe(cove::attention::Band::Bad,insightAt,insightAt,cove::attention::StorageTiming);
    CHECK(Render(m,M::kPgClassic,760,300,L"DashboardInsights")==0);
    CHECK(Render(m,M::kPgClassic,400,660,L"DashboardInsightsNarrow")==0);
    m.sideNav=1;
    CHECK(Render(m,M::kPgClassic,900,338,L"DashboardInsightsSide")==0);
    m.sideNav=0;m.dashboardExtras=0;m.dashboardInsights=false;
    m.dashboardLeaders={};m.dashboardAttention={};
    m.dashboardEdit=true;
    CHECK(Render(m,M::kPgClassic,760,336,L"DashboardEditor")==0);
    CHECK(Render(m,M::kPgClassic,400,660,L"DashboardEditorNarrow")==0);
    CHECK(DashboardEditorScrollChecks(m)==0);
    CHECK(m.studioAsk==M::kStudioNone);
    m.dashboardEdit=false;
    m.dashboardMask=2;
    CHECK(Render(m,M::kPgClassic,760,300,L"DashboardWorkOnly")==0);
    m.dashboardMask=6;m.sideNav=1;
    CHECK(Render(m,M::kPgClassic,900,300,L"DashboardWorkOnlySideNav")==0);
    m.sideNav=0;
    m.dashboardMask=7;
    auto beforeBright = m.brightPct;
    m.brightPct = -1;
    CHECK(Render(m, M::kPgControls, 720, 412, L"ControlsUnavailable") == 0);
    m.brightPct = 50;
    CHECK(Render(m, M::kPgControls, 720, 412, L"ControlsAvailable") == 0);
    CHECK(Render(m, M::kPgControls, 900, 412, L"ControlsWide") == 0);
    CHECK(Render(m, M::kPgControls, 400, 680, L"ControlsNarrow") == 0);
    m.brightPct = beforeBright;
    CHECK(Render(m, M::kPgLaunch, 900, 412, L"SystemActionsReview") == 0);
    CHECK(ToolTabGeometryChecks(m)==0);
    m.toolTab = M::kTabTimer;
    CHECK(Render(m, M::kPgTools, 900, 412, L"TimerReview") == 0);
    CHECK(Render(m, M::kPgTools, 760, 300, L"CompactTimer") == 0);
    m.toolTab=M::kTabFocus;
    CHECK(Render(m,M::kPgTools,760,300,L"FocusCustomSetup")==0);
    m.StartFocus(25,5);
    CHECK(Render(m,M::kPgTools,760,300,L"CompactFocus")==0);
    m.sideNav=1;CHECK(Render(m,M::kPgTools,900,300,L"CompactFocusSide")==0);m.sideNav=0;
    m.StopFocus();
    m.toolTab=M::kTabWatch;
    CHECK(Render(m,M::kPgTools,760,300,L"CompactWatch")==0);
    m.toolTab=M::kTabTimer;
    m.nowShortcutEdit = true;
    CHECK(Render(m, M::kPgHome, 720, 260, L"NowEdit") == 0);
    CHECK(Render(m, M::kPgHome, 400, 680, L"NowEditNarrow") == 0);
    m.nowShortcutEdit = false;
    CHECK(Render(m,M::kPgHome,720,372,L"QuickEditEnterFrame",100,false,Ui::Id("cv.chip",410))==0);
    CHECK(Render(m,M::kPgHome,720,372,L"QuickEditDoneFrame",100,false,Ui::Id("cv.chip",410))==0);
    m.nowShortcutMask=240;
    CHECK(Render(m,M::kPgHome,720,412,L"NowAltShortcuts")==0);
    m.nowShortcutMask = 0;
    CHECK(Render(m, M::kPgHome, 640, 340, L"NoShortcuts") == 0);
    m.nowShortcutMask = 15;
    CHECK(Render(m, M::kPgHome, 720, 412, L"NowReview") == 0);
    m.StartTimer(90);m.StartFocus(25,5);m.SwToggle();
    CHECK(Render(m,M::kPgHome,700,412,L"NowActiveCompact")==0);
    CHECK(Render(m,M::kPgHome,760,368,L"NowCompactProduct")==0);
    CHECK(NowAgendaChecks(m)==0);
    {
        const auto track=m.track;const bool has=m.hasTrack;
        m.hasTrack=true;m.track.title=L"Fixture song with a long title";m.track.artist=L"Fixture Artist";m.track.app=L"Fixture Player";
        m.track.playing=false;m.track.canPrev=m.track.canNext=m.track.canSeek=true;m.track.duration=600000000;
        CHECK(Render(m,M::kPgHome,400,372,L"NowMediaCompact")==0);
        CHECK(Render(m,M::kPgHome,700,372,L"NowMediaWide",175)==0);
        CHECK(Render(m,M::kPgMedia,900,412,L"FinalMediaSeekable")==0);
        CHECK(Render(m,M::kPgMedia,400,760,L"FinalMediaTallSeekable",150)==0);
        m.track.app=L"Browser";
        CHECK(Render(m,M::kPgMedia,900,412,L"FinalMediaSourceHover",175)==0);
        CHECK(Render(m,M::kPgMedia,400,760,L"FinalMediaSourceHoverTall",150,true)==0);
        const int compact=m.mediaCompact;m.mediaCompact=true;
        CHECK(Render(m,M::kPgMedia,640,412,L"FinalMediaSourceHoverCompact")==0);
        m.mediaCompact=compact;m.track.app=L"Fixture Player";
        m.track.canSeek=false;
        CHECK(Render(m,M::kPgMedia,900,412,L"FinalMediaNonseekable")==0);
        m.track.duration=0;
        CHECK(Render(m,M::kPgMedia,900,412,L"FinalMediaUnknownTimeline")==0);
        CHECK(Render(m,M::kPgMedia,400,760,L"FinalMediaTallUnknown",150)==0);
        m.track=track;m.hasTrack=has;
    }
    CHECK(Render(m,M::kPgHome,760,372,L"NowUnifiedHeight",175)==0);
    m.sideNav=1;
    CHECK(Render(m,M::kPgToday,900,372,L"TodayUnifiedHeight",175)==0);
    CHECK(Render(m,M::kPgControls,900,372,L"ControlsUnifiedHeight",175)==0);
    CHECK(Render(m,M::kPgClassic,900,372,L"DashboardUnifiedHeight",175)==0);
    m.sideNav=0;
    m.StopTimer();m.StopFocus();m.SwReset();
    CHECK(Render(m,M::kPgControls,700,412,L"ControlsCompact")==0);
    puts("Dashboard, controls and editable shortcut render checks passed");
    CHECK(Render(m, M::kPgHome, 640, 372, L"Tasks") == 0);
    CHECK(Render(m, M::kPgToday, 720, 412) == 0);
    CHECK(Render(m, M::kPgToday, 900, 412, L"TodayReview") == 0);
    CHECK(Render(m, M::kPgToday, 400, 680, L"TodayNarrow") == 0);
    CHECK(Render(m, M::kPgControls, 720, 412) == 0);
    CHECK(Render(m, M::kPgLaunch, 720, 412) == 0);
    CHECK(Render(m, M::kPgShelf, 640, 340) == 0);
    CHECK(Render(m, -1, 720, 412, L"Appearance") == 0);
    m.shelfField = M::kShelfNote;
    m.shelfEdit = L"Book rehearsal room";
    CHECK(Render(m, M::kPgShelf, 640, 340, L"Write") == 0);
    m.CommitShelfNote();
    CHECK(m.shelf.Items().size() == 1 && m.shelf.Items().front().text == L"Book rehearsal room");
    CHECK(Render(m, M::kPgShelf, 800, 412, L"Note") == 0);
    CHECK(Render(m, M::kPgShelf, 400, 600, L"Note") == 0);
    m.shelf.Remove(m.shelf.Items().front().id, false);
    for (int scale : {100, 150, 200}) {
        for (bool light : {true, false}) {
            auto render = [&](int id, UINT w, UINT h, const wchar_t* label) {
                auto name = std::wstring(label) + (light ? L"-light-" : L"-dark-") + std::to_wstring(scale);
                return Render(m, id, w, h, name.c_str(), scale, light);
            };
            CHECK(render(M::kPgHome, 640, 372, L"Tasks") == 0);
            CHECK(render(M::kPgToday, 720, 412, L"Today") == 0);
            CHECK(render(M::kPgShelf, 640, 340, L"Shelf") == 0);
            CHECK(render(M::kPgControls, 720, 412, L"Controls") == 0);
            CHECK(render(M::kPgClassic, 900, 412, L"Dashboard") == 0);
            CHECK(render(-1, 720, 412, L"Appearance") == 0);
            m.shelfHot = true;
            CHECK(render(M::kPgShelf, 640, 340, L"Drop") == 0);
            m.shelfHot = false;
        }
    }
    m.shelfHot = true;
    CHECK(Render(m, M::kPgShelf, 640, 340, L"Drop") == 0);
    m.dropX = 648; m.dropY = 175;
    CHECK(Render(m, M::kPgShelf, 720, 412, L"Drop") == 0);
    auto reduced = m.reduceMotion;
    m.reduceMotion = 1;
    CHECK(Render(m, M::kPgShelf, 400, 600, L"DropStill") == 0);
    m.reduceMotion = reduced;
    m.shelfHot = false;
    m.shelfField=M::kShelfNote;m.shelfNoteFor=0;m.shelfEdit=L"Original test note";m.CommitShelfNote();
    CHECK(m.shelf.Items().size()==1);
    m.shelfDropAt=GetTickCount64()-300;
    m.shelfSuccessAt=GetTickCount64()-220;
    CHECK(Render(m,M::kPgShelf,720,412,L"DropSuccess")==0);
    m.shelfSuccessAt=m.shelfDropAt=0;
    m.shelf.Remove(m.shelf.Items().front().id,false);
    // Review the real visual library, not just an empty Shelf.
    const auto workCollection=m.shelf.AddCollection(L"Work");
    const auto researchCollection=m.shelf.AddCollection(L"Research");
    CHECK(workCollection&&researchCollection&&m.shelf.PinCollection(workCollection,true));
    CHECK(m.shelf.AddText(L"Meeting notes: validate the new settings with the test profile."));
    CHECK(m.shelf.AssignCollection(m.shelf.Items().front().id,workCollection));
    CHECK(m.shelf.AddText(L"https://example.com/design/guide"));
    CHECK(m.shelf.AssignCollection(m.shelf.Items().front().id,researchCollection));
    CHECK(m.shelf.AddText(L"#87B8C4"));
    CHECK(m.shelf.AddText(L"int count = 0;\nfor (int i = 0; i < 5; ++i) { count += i; }"));
    CHECK(m.shelf.AddFiles({std::filesystem::absolute(L"README.md").wstring()}));
    CHECK(Render(m,M::kPgShelf,800,412,L"ShelfLibrary",100)==0);
    CHECK(Render(m,M::kPgShelf,400,600,L"ShelfLibraryNarrow",200)==0);
    CHECK(Render(m,M::kPgShelf,320,412,L"ShelfFiltersCompact",200)==0);
    CHECK(Render(m,M::kPgShelf,800,412,L"ShelfCollections",100,false,Ui::Id("sh.scope.collection"))==0);
    std::vector<uint32_t> sampleCollections;
    for(int i=1;i<=10;++i){
        auto added=m.shelf.AddCollection(L"Design review and references "+std::to_wstring(i));
        CHECK(added);sampleCollections.push_back(added);
    }
    CHECK(Render(m,M::kPgShelf,400,600,L"ShelfCollectionsNarrow",200)==0);
    CHECK(Render(m,M::kPgShelf,800,412,L"ShelfCollectionsScroll",100)==0);
    CHECK(Render(m,M::kPgShelf,800,412,L"ShelfCollectionsClose",100,false,Ui::Id("sh.lib.done"))==0);
    for(int scale:{100,125,150,175,200})CHECK(CollectionChecks(m,scale)==0);
    for(auto id:sampleCollections)CHECK(m.shelf.RemoveCollection(id));
    CHECK(m.shelf.RemoveCollection(workCollection)&&m.shelf.RemoveCollection(researchCollection));
    while(!m.shelf.Items().empty())m.shelf.Remove(m.shelf.Items().front().id,false);
    CHECK(ShelfCollectionStackChecks(m)==0);
    CHECK(LaunchDragChecks(m)==0);
    CHECK(LaunchTextChecks(m)==0);
    CHECK(FieldLayoutChecks()==0);
    CHECK(WeatherStatusChecks()==0);
    CHECK(CalendarWeatherRowChecks(m,cfg)==0);
    CHECK(Render(m, M::kPgLinks, 700, 372, L"LaunchLinksDark") == 0);
    CHECK(Render(m, M::kPgLinks, 400, 660, L"LaunchLinksNarrow", 150, true) == 0);
    const auto originalLinks=m.launchLinks;
    CHECK(originalLinks.size()==14);
    CHECK(Render(m,M::kPgLinks,700,372,L"LaunchOpen",100,false,Ui::Id("launch.tile",0))==0);
    CHECK(Render(m,M::kPgLinks,700,372,L"LaunchManage",100,false,Ui::Id("launch.manage"))==0);
    CHECK(m.launchManaging);
    CHECK(Render(m,M::kPgLinks,700,372,L"LaunchAdd",100,false,Ui::Id("launch.add"))==0);
    CHECK(m.launchEditing&&m.field==M::kFieldLinkName);
    m.fieldEdit=L"Documentation";m.CommitField();
    CHECK(m.field==M::kFieldLinkUrl);
    m.fieldEdit=L"file:///unsafe";CHECK(!m.CommitLaunchEdit()&&m.launchLinks==originalLinks);
    m.fieldEdit=L"https://example.com/docs";
    CHECK(Render(m,M::kPgLinks,700,372,L"LaunchIconInitials",100,false,Ui::Id("launch.icon.initials"))==0);
    CHECK(m.launchEditing&&m.launchDraft.icon==L"i"&&m.launchLinks==originalLinks);
    CHECK(Render(m,M::kPgLinks,400,372,L"LaunchIconGlobe",150,true,Ui::Id("launch.icon.globe"))==0);
    CHECK(m.launchDraft.icon==L"g"&&m.launchLinks==originalLinks);
    CHECK(Render(m,M::kPgLinks,400,372,L"LaunchIconPickRequested",150,true,Ui::Id("launch.icon.image"))==0);
    CHECK(m.launchIconPickRequested&&m.launchDraft.icon==L"g"&&m.launchLinks==originalLinks);
    m.launchIconPickRequested=false; // only the production owner-modal dispatcher consumes it
    CHECK(Render(m,M::kPgLinks,700,372,L"LaunchSave",100,false,Ui::Id("launch.save"))==0);
    CHECK(m.launchLinks.size()==originalLinks.size()+1&&!m.launchEditing);
    const auto added=m.launchLinks.back();
    CHECK(added.icon==L"g"&&cove::launch::Decode(sys::ReadText(L"CoveLaunchLinks"))==m.launchLinks);
    const auto savedOrder=m.launchLinks;
    CHECK(!m.MoveLaunchSelection(1));
    CHECK(Render(m,M::kPgLinks,400,372,L"LaunchLast",150,true)==0);
    CHECK(m.launchScroll>0&&m.launchSelected==14&&!m.launchEditing&&m.launchLinks==savedOrder);
    CHECK(m.MoveLaunchSelection(-1));
    CHECK(Render(m,M::kPgLinks,400,372,L"LaunchEarlier",150,true)==0);
    CHECK(m.launchSelected==13&&m.launchLinks[13]==added);
    CHECK(m.MoveLaunchSelection(1));
    CHECK(Render(m,M::kPgLinks,400,372,L"LaunchLater",150,true)==0);
    CHECK(m.launchSelected==14&&m.launchLinks==savedOrder);
    m.launchScroll=0;
    CHECK(Render(m,M::kPgLinks,700,372,L"LaunchSelect",100,false,Ui::Id("launch.tile",0))==0);
    CHECK(m.launchSelected==0&&!m.launchEditing);
    CHECK(!m.MoveLaunchSelection(-1));
    CHECK(Render(m,M::kPgLinks,700,372,L"LaunchFirst",100,false)==0);
    CHECK(m.launchLinks==savedOrder);
    sys::failShortcutSave=true;
    CHECK(!m.MoveLaunchSelection(1));
    CHECK(Render(m,M::kPgLinks,700,372,L"LaunchSaveFailed",100,false)==0);
    CHECK(m.launchSaveFailed&&m.launchSelected==0&&m.launchLinks==savedOrder);
    sys::failShortcutSave=false;
    CHECK(m.MoveLaunchSelection(1));
    CHECK(Render(m,M::kPgLinks,700,372,L"LaunchMove",100,false)==0);
    CHECK(m.launchLinks[1]==originalLinks[0]&&m.launchSelected==1&&!m.launchSaveFailed&&!m.launchEditing);
    CHECK(cove::launch::Decode(sys::ReadText(L"CoveLaunchLinks"))==m.launchLinks);
    CHECK(Render(m,M::kPgLinks,400,660,L"LaunchMoveNarrow",150,true)==0);
    CHECK(Render(m,M::kPgLinks,700,372,L"LaunchEdit",100,false,Ui::Id("launch.edit"))==0);
    CHECK(m.launchEditing&&m.launchEditIndex==1);
    m.fieldEdit=L"Discard edit";
    CHECK(Render(m,M::kPgLinks,700,372,L"LaunchIconDiscard",100,false,Ui::Id("launch.icon.initials"))==0);
    CHECK(m.launchDraft.icon==L"i"&&m.launchLinks[1]==originalLinks[0]);
    CHECK(Render(m,M::kPgLinks,700,372,L"LaunchCancel",100,false,Ui::Id("launch.cancel"))==0);
    CHECK(!m.launchEditing&&m.launchManaging&&m.launchLinks[1]==originalLinks[0]);
    CHECK(Render(m,M::kPgLinks,700,372,L"LaunchEditAgain",100,false,Ui::Id("launch.edit"))==0);
    m.fieldEdit=L"Renamed";m.CommitField();m.fieldEdit=L"https://example.com/renamed";
    CHECK(m.CommitLaunchEdit()&&m.launchLinks[1].name==L"Renamed");
    CHECK(cove::launch::Decode(cove::launch::Encode(m.launchLinks))==m.launchLinks);
    m.launchEditing=true;m.launchEditIndex=1;m.launchDraft=m.launchLinks[1];
    CHECK(Render(m,M::kPgLinks,700,372,L"LaunchRemove",100,false,Ui::Id("launch.remove"))==0);
    CHECK(m.launchLinks.size()==originalLinks.size()&&!m.launchEditing);
    CHECK(Render(m,M::kPgLinks,700,372,L"LaunchDone",100,false,Ui::Id("launch.manage"))==0);
    CHECK(!m.launchManaging&&!m.launchEditing&&m.field==M::kFieldNone);
    CHECK(cove::launch::Decode(sys::ReadText(L"CoveLaunchLinks"))==m.launchLinks);
    m.launchLinks=originalLinks;m.launchManaging=false;m.launchScroll=0.f;m.CancelLaunchEdit();
    puts("Launch navigation, mocked browser handoff, add/edit/reorder/remove and safe URLs passed");
    CHECK(Render(m, M::kPgLaunch, 900, 412) == 0);
    CHECK(Render(m, M::kPgLaunch, 400, 730) == 0);
    CHECK(Render(m, M::kPgHome, 720, 412, L"Idle") == 0);
    CHECK(Render(m, M::kPgToday, 780, 412) == 0);
    CHECK(Render(m, M::kPgControls, 800, 412) == 0);
    m.fieldEdit.clear();
    CHECK(Render(m, M::kPgFind, 900, 412, L"FindReview") == 0);
    m.fieldEdit = L"all commands";
    CHECK(Render(m, M::kPgFind, 900, 412, L"FindBrowse") == 0);
    CHECK(SnipActionChecks(m)==0);
    CHECK(FindScrollChecks(m)==0);
    CHECK(DrawerChecks::FindOffscreen()==0);
    // A retained query after pinned Find loses focus must remain passive.
    m.field=M::kFieldNone;
    m.fieldEdit = L"themes";
    CHECK(Render(m, M::kPgFind, 900, 412, L"Themes") == 0);
    CHECK(Render(m, M::kPgFind, 400, 600, L"Themes") == 0);
    CHECK(Render(m,M::kPgFind,900,412,L"ThemeSelection",100,false,Ui::Id("cv.palette",5))==0);
    CHECK(m.look==1&&m.fieldEdit==L"themes"&&m.coveResult==5&&m.field==M::kFieldNone);
    // Deliberate field activation precedes keyboard/palette selection.
    m.field=M::kFieldCommand;
    for(int pick:{4,5,18,19,4,5}) {
        CHECK(Render(m,M::kPgFind,900,412,L"ThemeSelection",100,false,Ui::Id("cv.palette",pick))==0);
        CHECK(m.look==(pick==4||pick==18?2:pick==19?5:1)&&m.fieldEdit==L"themes"&&m.coveResult==pick&&m.field==M::kFieldCommand);
    }
    puts("Theme selection retains all twenty swatches on the actual clicked frame");
    auto oldNet=m.net;const float oldPing=m.pingMs;
    m.net.upBps=4200;m.net.downBps=14000;m.pingMs=28;
    CHECK(Render(m,M::kPgNetwork,900,412,L"NetworkMetrics",100,true)==0);
    CHECK(Render(m,M::kPgNetwork,720,412,L"NetworkMetrics",150,true)==0);
    CHECK(ScrollbarFeedbackChecks()==0);
    CHECK(MixerScrollChecks(m)==0);
    CHECK(BluetoothOrbitChecks(m)==0);
    CHECK(AcceptanceRenderChecks(m)==0);
    CHECK(Render(m,M::kPgHome,900,412,L"CalendarSpacing")==0);
    CHECK(Render(m,M::kPgHome,400,600,L"CalendarSpacing")==0);
    CHECK(CalendarGuideChecks(m,640,340)==0);
    CHECK(CalendarGuideChecks(m,320,412)==0);
    m.net=oldNet;m.pingMs=oldPing;
    // Submit via Enter requires that Find owns the command field.
    m.field=M::kFieldCommand;
    m.coveResult = 19;
    Submit(m);
    CHECK(m.look == M::kLookStarfall && m.accentHex == 0xF8E591);
    CHECK(m.field==M::kFieldCommand&&m.fieldEdit==L"themes"&&m.covePage!=M::kPgHome);
    m.coveResult = 0;
    m.fieldEdit = L"theme cove";
    Submit(m);
    CHECK(m.look == 3 && m.customBg == 0x0B0B0D && m.accentHex == 0x5B8CFF);
    m.covePage = -1;
    m.wx.valid = true;
    m.wx.code = 63;
    m.wx.tempC = 15;
    m.wx.isDay = true;
    CHECK(Render(m, M::kPgHome, 900, 412, L"Rain") == 0);
    m.wx.code = 73;
    m.wx.tempC = -4;
    CHECK(Render(m, M::kPgHome, 900, 412, L"Snow") == 0);
    m.wx.code = 95;
    m.wx.isDay = false;
    CHECK(Render(m, M::kPgHome, 400, 660, L"Storm") == 0);
    m.wx = {};
    CHECK(Render(m, M::kPgScenes, 400, 600) == 0);
    CHECK(Render(m, M::kPgToday, 400, 600) == 0);
    CHECK(Render(m, M::kPgScenes, 900, 412) == 0);
    CHECK(Render(m, M::kPgToday, 400, 730) == 0);
    m.StartTimer(150);
    m.StartFocus(25, 5);
    m.SwToggle();
    CHECK(m.LiveCount() == 3 && m.LiveAt(1) == M::kActWatch && m.LiveAt(2) == M::kActFocus);
    CHECK(m.ActivityText(m.LiveAt(0)) == L"2:30" && m.ActivityText(m.LiveAt(2)) == L"25m");
    CHECK(Render(m, M::kPgHome, 900, 413) == 0);
    CHECK(Render(m, M::kPgHome, 720, 412) == 0);
    m.hasTrack = true;
    m.track.title = L"A title that is deliberately rather long";
    m.track.artist = L"Example artist";
    m.track.app = L"Media";
    m.track.playing = true;
    CHECK(Render(m, M::kPgHome, 400, 680) == 0);
    m.hasTrack = false;
    m.StopTimer();
    m.StopFocus();
    m.SwReset();
    m.todos.clear();
    if (live) {
        CHECK(IslandChecks::Window(m) == 0);
        CHECK(StageChecks::CoverTransition(m)==0);
        m.wx.valid = false;
        m.contextPin = 1;
        m.newsDue=false;m.tourNext=0; // exercise the tray, not the first-run overlays
        struct CursorRestore { POINT where{}; CursorRestore(){GetCursorPos(&where);} ~CursorRestore(){SetCursorPos(where.x,where.y);} } cursorRestore;
        const int oldInitial=m.initialTab;
        m.SetPref(m.initialTab,L"CoveInitialTab",2);
        auto win = std::make_unique<Drawer>(cfg, m);
        const int oldHud=m.hud;
        m.hud=1;
        CHECK(win->Create(GetModuleHandleW(nullptr)));
        CHECK(DrawerChecks::Anchors(*win)==0);
        m.hud=oldHud;
        win->Welcome();
        HWND compact = FindWindowW(L"CoveDeskPill", nullptr);
        CHECK(compact && IsWindowVisible(compact));
        app_icon::RefreshExisting();
        auto checkIcons=[&]{
            for(HWND window:{win->Hwnd(),compact}){
                if(SendMessageW(window,WM_GETICON,ICON_BIG,0)!=reinterpret_cast<LRESULT>(app_icon::WindowIcon(window,false))||
                   SendMessageW(window,WM_GETICON,ICON_SMALL,0)!=reinterpret_cast<LRESULT>(app_icon::WindowIcon(window,true)))return false;
            }
            return true;
        };
        CHECK(checkIcons());
        const auto blackIcon=SendMessageW(win->Hwnd(),WM_GETICON,ICON_BIG,0);CHECK(blackIcon);
        m.SetPref(m.appIcon,L"CoveAppIcon",app_icon::kWhite);
        CHECK(checkIcons()&&SendMessageW(win->Hwnd(),WM_GETICON,ICON_BIG,0)!=blackIcon);
        m.SetPref(m.appIcon,L"CoveAppIcon",app_icon::kBlack);
        CHECK(checkIcons()&&SendMessageW(win->Hwnd(),WM_GETICON,ICON_BIG,0)==blackIcon);
        puts("Native drawer and desktop island switch both icon sizes without restart");
        CHECK(DrawerChecks::FloatingReveal(*win)==0);
        CHECK(DrawerChecks::DodgeRouting(*win)==0);
        SendMessageW(win->Hwnd(),WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(5,1));
        SendMessageW(win->Hwnd(),WM_LBUTTONUP,0,MAKELPARAM(5,1));
        CHECK(IsWindowVisible(compact)); // clicking the invisible reveal strip cannot expand
        CHECK(DrawerChecks::StartupShelf(*win)==0);
        m.SetPref(m.initialTab,L"CoveInitialTab",oldInitial);
        CHECK(!IsWindowVisible(compact)); // the expanded shell takes ownership synchronously
        CHECK(DrawerChecks::Onboarding(*win)==0);
        CHECK(DrawerChecks::AppearanceContinuity(*win)==0);
        CHECK(DrawerChecks::CornerCoverage(*win)==0);
        CHECK(DrawerChecks::NowArtworkHandoff(*win)==0);
        for (int i = 0; i < 6; i++) {
            // These interaction and paint fixtures exercise explicit on-screen pins.
            sys::SaveNum((L"CovePinDock"+std::to_wstring(i)).c_str(),0);
            cove::TogglePin(m, i);
            CHECK(cove::HasPin(i)); // explicitly requested auxiliary widget, not a second island
            CHECK(cove::PinStartupForCheck(i)); // actual first paint must precede exposure
        }
        CHECK(!IsWindowVisible(compact));
        cove::UpdatePins(false);
        for(int i=0;i<6;++i)CHECK(cove::HasPin(i));
        CHECK(cove::PinsNeedMeters());
        CHECK(DrawerChecks::PinAppearanceHandoff(*win)==0);
        CHECK(cove::PinMenuForCheck(m));
        // Actual floating widget HWND accepts disabled transport clicks without
        // moving/closing the window; the portable dispatcher verifies host calls.
        HWND musicPin=FindWindowW(L"CoveFloatingTool",L"Music");CHECK(musicPin);
        const bool oldTrack=m.hasTrack,oldPrev=m.track.canPrev,oldNext=m.track.canNext;
        const auto priorDuration=m.track.duration;
        m.hasTrack=true;m.track.duration=0;CHECK(cove::PinProgressForCheck(0)==0);
        m.track.duration=priorDuration;
        m.hasTrack=false;RECT musicBefore{},musicAfter{};CHECK(GetWindowRect(musicPin,&musicBefore));
        const int musicDpi=GetDpiForWindow(musicPin);
        for(auto action:{cove::PinMediaAction::Previous,cove::PinMediaAction::Toggle,cove::PinMediaAction::Next}){
            const int px=MulDiv(static_cast<int>(cove::PinMediaCenter(284,action)),musicDpi,96);
            const int py=MulDiv(static_cast<int>(cove::kPinMediaControlY),musicDpi,96);
            SendMessageW(musicPin,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(px,py));
            CHECK(IsWindow(musicPin)&&GetWindowRect(musicPin,&musicAfter)&&EqualRect(&musicBefore,&musicAfter));
        }
        m.hasTrack=true;m.track.canPrev=false;m.track.canNext=true;cove::UpdatePins(false);UpdateWindow(musicPin);
        const auto capabilityRaster=cove::PinRasterCount(0);
        m.track.canPrev=true;cove::UpdatePins(false);UpdateWindow(musicPin);
        CHECK(cove::PinRasterCount(0)>capabilityRaster);
        m.hasTrack=oldTrack;m.track.canPrev=oldPrev;m.track.canNext=oldNext;cove::UpdatePins(false);
        // Fixed idle content skips the periodic invalidation; changed content still paints.
        m.StopTimer();
        HWND timerPin=FindWindowW(L"CoveFloatingTool",L"Timer");
        CHECK(timerPin);cove::UpdatePins(false);UpdateWindow(timerPin);
        CHECK(cove::PinProgressForCheck(1)==0);
        CHECK(cove::PinCompletionLevel(100,100,false)==8&&cove::PinCompletionLevel(100,700,false)==4);
        CHECK(cove::PinCompletionLevel(100,1299,false)==1&&cove::PinCompletionLevel(100,1300,false)==0);
        CHECK(cove::PinCompletionLevel(100,700,true)==8&&cove::PinCompletionLevel(0,700,true)==0);
        m.timerCompletedAt=GetTickCount64();cove::UpdatePins(false);UpdateWindow(timerPin);
        CHECK(cove::PinProgressForCheck(1)==128);
        m.StartTimer(60);cove::UpdatePins(false);UpdateWindow(timerPin);
        CHECK(m.timerCompletedAt==0&&cove::PinProgressForCheck(1)<128);
        m.StopTimer();cove::UpdatePins(false);UpdateWindow(timerPin);
        CHECK(cove::PinProgressForCheck(1)==0);
        m.timerCompletedAt=GetTickCount64()-1300;cove::UpdatePins(false);UpdateWindow(timerPin);
        CHECK(cove::PinProgressForCheck(1)==0);
        m.timerCompletedAt=0;
        puts("Timer rail: completion pulse, early restart, expiry and cancelled idle zero verified");
        // Both phases have distinct semantic ink and independently reset progress;
        // high contrast continues to use the selected system theme and labels.
        CHECK(cove::BreakAccentRgb(0x5B8CFF)==0x80DDBB&&cove::BreakAccentRgb(0x72CABE)==0xF2C66D);
        m.StartFocus(25,5);
        CHECK(!cove::PinBreakForCheck()&&cove::PinProgressForCheck(2)==0);
        m.FocusPause(true);m.focusHeld=m.focusLen/2;
        CHECK(cove::PinProgressForCheck(2)==64);
        m.focusBreak=true;m.focusPaused=false;m.focusLen=300000;m.focusEnd=GetTickCount64()+m.focusLen;
        cove::UpdatePins(false);
        CHECK(cove::PinBreakForCheck()&&cove::PinProgressForCheck(2)==0);
        m.FocusPause(true);m.focusHeld=m.focusLen/2;
        CHECK(cove::PinBreakForCheck()&&cove::PinProgressForCheck(2)==64);
        m.StopFocus();cove::UpdatePins(false);
        CHECK(!cove::PinBreakForCheck()&&cove::PinProgressForCheck(2)==0);
        puts("Focus and break pin colors and reset progress verified");
        ValidateRect(timerPin,nullptr);
        const auto rasterBefore=cove::PinRasterCount(1);CHECK(rasterBefore>0);
        for(int paint=0;paint<10;++paint){InvalidateRect(timerPin,nullptr,FALSE);UpdateWindow(timerPin);}
        CHECK(cove::PinRasterCount(1)==rasterBefore);
        cove::UpdatePins(false);
        CHECK(!GetUpdateRect(timerPin,nullptr,FALSE));
        const int beforeMinutes=m.nowTimerMins;
        m.nowTimerMins=beforeMinutes+1;
        cove::UpdatePins(false);
        CHECK(GetUpdateRect(timerPin,nullptr,FALSE));
        UpdateWindow(timerPin);CHECK(cove::PinRasterCount(1)>rasterBefore);
        m.nowTimerMins=beforeMinutes;
        cove::UpdatePins(true);
        for(int i=0;i<6;++i)CHECK(!cove::HasPin(i));
        CHECK(!cove::PinsNeedMeters());
        puts("Pin refresh invalidates only changed content; stats sampling availability verified");
        // Route actual mirrored timer buttons on both sides. The first click
        // reveals the tucked pin without activating its underlying action.
        const int timerPriorDock=sys::ReadNum(L"CovePinDock1",0),timerPriorReduce=m.reduceMotion;
        m.reduceMotion=1;
        for(int edge:{1,2}){
            sys::SaveNum(L"CovePinDock1",edge);
            m.StopTimer();cove::TogglePin(m,1);
            HWND h=FindWindowW(L"CoveFloatingTool",L"Timer");CHECK(h);
            CHECK(cove::PinStartupForCheck(1));
            RECT tuckedBefore{},tuckedAfter{};CHECK(GetWindowRect(h,&tuckedBefore));
            m.timerCompletedAt=GetTickCount64();cove::UpdatePins(false);UpdateWindow(h);
            CHECK(GetWindowRect(h,&tuckedAfter)&&EqualRect(&tuckedBefore,&tuckedAfter));
            const cove::PinPanelLayout layout{284.f,edge==1};
            const int dpi=GetDpiForWindow(h);
            auto click=[&](float x,float y){
                SendMessageW(h,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(
                    MulDiv(static_cast<int>(x),dpi,96),MulDiv(static_cast<int>(y),dpi,96)));
            };
            click(edge==1?280.f:4.f,35.f);CHECK(!m.timerOn);
            click(layout.Center(284.f-68.f),35.f);CHECK(m.timerOn);
            click(layout.Center(284.f-39.f),35.f);CHECK(!m.timerOn);
            cove::UpdatePins(true);
        }
        sys::SaveNum(L"CovePinDock1",timerPriorDock);m.reduceMotion=timerPriorReduce;
        puts("Mirrored timer controls and tucked completion preserve native placement");
        // Render real hidden Performance HWNDs, on both edges. Change CPU
        // and RAM separately; pixel samples come from the actual D2D cache.
        const int priorStatDock=sys::ReadNum(L"CovePinDock3",0), priorStatReduce=m.reduceMotion;
        const auto priorCpuHistory=m.cpuHist,priorRamHistory=m.ramHist;
        m.reduceMotion=1;
        for(int statEdge:{1,2}){
            sys::SaveNum(L"CovePinDock3",statEdge);
            m.cpuHist.Push(0.f);m.ramHist.Push(0.f);
            cove::TogglePin(m,3);
            HWND statPin=FindWindowW(L"CoveFloatingTool",L"Performance");
            CHECK(statPin&&cove::HasPin(3));
            CHECK(cove::PinStartupForCheck(3)); // partial-preview backing repainted on both edges
            cove::UpdatePins(false);InvalidateRect(statPin,nullptr,FALSE);UpdateWindow(statPin);
            const auto emptyCpu=cove::PinRailPixelForCheck(3,false),emptyRam=cove::PinRailPixelForCheck(3,true);
            CHECK(emptyCpu!=CLR_INVALID&&emptyRam!=CLR_INVALID);
            m.cpuHist.Push(1.f);cove::UpdatePins(false);UpdateWindow(statPin);
            CHECK(cove::PinRailPixelForCheck(3,false)!=emptyCpu&&cove::PinRailPixelForCheck(3,true)==emptyRam);
            const auto fullCpu=cove::PinRailPixelForCheck(3,false);
            m.ramHist.Push(1.f);cove::UpdatePins(false);UpdateWindow(statPin);
            CHECK(cove::PinRailPixelForCheck(3,false)==fullCpu&&cove::PinRailPixelForCheck(3,true)!=emptyRam);
            const auto fullRam=cove::PinRailPixelForCheck(3,true);
            m.cpuHist.Push(-1.f);cove::UpdatePins(false);UpdateWindow(statPin);
            CHECK(cove::PinRailPixelForCheck(3,false)==emptyCpu&&cove::PinRailPixelForCheck(3,true)==fullRam);
            m.ramHist.Push(-1.f);cove::UpdatePins(false);UpdateWindow(statPin);
            CHECK(cove::PinRailPixelForCheck(3,false)==emptyCpu&&cove::PinRailPixelForCheck(3,true)==emptyRam);
            const auto raster=cove::PinRasterCount(3);CHECK(raster>0);
            cove::UpdatePins(false);CHECK(!GetUpdateRect(statPin,nullptr,FALSE));
            CHECK(cove::PinRasterCount(3)==raster);
            cove::UpdatePins(true);
        }
        m.cpuHist=priorCpuHistory;m.ramHist=priorRamHistory;
        sys::SaveNum(L"CovePinDock3",priorStatDock);m.reduceMotion=priorStatReduce;
        puts("Performance rail: actual independent CPU/RAM raster on each docked edge");
        // Auto-hidden widgets expose just their progress rail, then expand on hover.
        const int priorDock=sys::ReadNum(L"CovePinDock1",0), priorReduce=m.reduceMotion;
        const auto priorPlacement=sys::ReadText(L"CovePinPlacement1");
        m.reduceMotion=1;sys::SaveNum(L"CovePinDock1",0);
        cove::TogglePin(m,1);
        HWND freePin=FindWindowW(L"CoveFloatingTool",L"Timer");CHECK(freePin);
        const auto anchor=MonitorFromWindow(freePin,MONITOR_DEFAULTTONEAREST);
        MONITORINFO pinInfo{sizeof(pinInfo)};CHECK(GetMonitorInfoW(anchor,&pinInfo));
        const RECT pinWork=pinInfo.rcWork;
        const int pinScale=static_cast<int>(GetDpiForWindow(freePin));
        const int pinHeight=MulDiv(70,pinScale,96),pinWidth=MulDiv(284,pinScale,96);
        const int pinX=cove::PinCoordinate(2500,pinWork.left,pinWork.right,pinWidth);
        const int pinY=cove::PinCoordinate(5000,pinWork.top,pinWork.bottom,pinHeight);
        CHECK(SetWindowPos(freePin,nullptr,pinX,pinY,0,0,SWP_NOSIZE|SWP_NOZORDER|SWP_NOACTIVATE));
        SendMessageW(freePin,WM_EXITSIZEMOVE,0,0);
        const auto savedPin=sys::ReadText(L"CovePinPlacement1");
        CHECK(cove::PinPlacement::Decode(savedPin).monitor==sys::ScreenId(anchor));
        cove::UpdatePins(true);cove::TogglePin(m,1);
        freePin=FindWindowW(L"CoveFloatingTool",L"Timer");RECT placed{};
        CHECK(freePin&&GetWindowRect(freePin,&placed)&&placed.left==pinX&&placed.top==pinY);
        cove::UpdatePins(true);
        // A disconnected display falls back without losing its stored anchor.
        CHECK(SetCursorPos(pinWork.left+20,pinWork.top+20));
        const auto absent=cove::PinPlacement{L"fixture-absent",0,5000}.Encode();
        sys::SaveText(L"CovePinPlacement1",absent);sys::SaveNum(L"CovePinDock1",1);
        cove::TogglePin(m,1);HWND leftPin=FindWindowW(L"CoveFloatingTool",L"Timer");
        CHECK(leftPin&&GetWindowRect(leftPin,&placed)&&placed.top==pinY);
        CHECK(placed.right==pinWork.left+MulDiv(8,pinScale,96));
        CHECK(sys::ReadText(L"CovePinPlacement1")==absent);
        cove::UpdatePins(true);
        sys::SaveText(L"CovePinPlacement1",savedPin);
        sys::nums.erase(L"CovePinDock1"); // first opening defaults to the right edge
        cove::TogglePin(m,1);
        HWND docked=FindWindowW(L"CoveFloatingTool",L"Timer");
        CHECK(docked && cove::HasPin(1));
        CHECK(GetWindowRect(docked,&placed)&&placed.left==pinWork.right-MulDiv(8,pinScale,96));
        HRGN gr=CreateRectRgn(0,0,0,0);RECT collapsed{};
        CHECK(gr && GetWindowRgn(docked,gr)!=ERROR && GetRgnBox(gr,&collapsed)!=NULLREGION);
        CHECK(collapsed.right-collapsed.left<=MulDiv(9,GetDpiForWindow(docked),96));
        SendMessageW(docked,WM_MOUSEMOVE,0,MAKELPARAM(2,12));RECT expanded{};
        CHECK(GetWindowRgn(docked,gr)!=ERROR && GetRgnBox(gr,&expanded)!=NULLREGION);
        CHECK(expanded.right-expanded.left>collapsed.right-collapsed.left+50);
        DeleteObject(gr);cove::UpdatePins(true);
        sys::SaveNum(L"CovePinDock1",2);
        m.reduceMotion=0;
        const int priorMotion=m.coveMotion;m.coveMotion=0;
        cove::TogglePin(m,1);docked=FindWindowW(L"CoveFloatingTool",L"Timer");
        CHECK(docked);
        RECT startRail{};
        CHECK(GetWindowRect(docked,&startRail)&&startRail.top==pinY);
        CHECK(startRail.left==pinWork.right-MulDiv(8,pinScale,96));
        // Drive the one-shot preview, outside timeout and manual hover separately.
        auto slideSample=[&](bool show){
            RECT beforeSlide{};GetWindowRect(docked,&beforeSlide);
            RECT previous{};GetWindowRect(docked,&previous);
            int moves=0,maxStep=0;
            for(int i=0;i<48;++i){
                Sleep(12);SendMessageW(docked,WM_TIMER,2,0);
                RECT next{};GetWindowRect(docked,&next);
                if(next.top!=pinY||next.left<pinWork.right-pinWidth||next.left>startRail.left)return false;
                int delta=std::abs((int)(next.left-previous.left));
                if(delta){++moves;maxStep=(std::max)(maxStep,delta);}
                previous=next;
            }
            printf("Dock motion: %d distinct samples, max step %d px\n",moves,maxStep);
            return moves>=4&&maxStep<=MulDiv((int)anim::kPinPresentStep,pinScale,96)+1&&
                (show?previous.left<beforeSlide.left:previous.left>beforeSlide.left);
        };
        SendMessageW(docked,WM_TIMER,3,0);CHECK(slideSample(true));
        CHECK(GetWindowRect(docked,&placed)&&placed.left>pinWork.right-pinWidth);
        CHECK(std::abs(placed.left-startRail.left+MulDiv(60,pinScale,96))<=2);
        SendMessageW(docked,WM_TIMER,3,0);CHECK(slideSample(false));
        CHECK(GetWindowRect(docked,&placed)&&std::abs(placed.left-startRail.left)<=2);
        SendMessageW(docked,WM_MOUSEMOVE,0,MAKELPARAM(2,12));CHECK(slideSample(true));
        // A real mid-fade close/reopen must continue from the applied alpha,
        // never briefly vanish or flash opaque.
        BYTE beforeAlpha=0,afterAlpha=0;DWORD layeredFlags=0;COLORREF colorKey=0;
        // The synthetic slide timer above does not dispatch the opening
        // opacity timer, so explicitly settle it before reversing.
        for(int fade=0;fade<16;++fade){Sleep(16);SendMessageW(docked,WM_TIMER,1,0);}
        cove::TogglePin(m,1);Sleep(25);SendMessageW(docked,WM_TIMER,1,0);
        CHECK(GetLayeredWindowAttributes(docked,&colorKey,&beforeAlpha,&layeredFlags)&&beforeAlpha>0);
        cove::TogglePin(m,1);Sleep(12);SendMessageW(docked,WM_TIMER,1,0);
        CHECK(GetLayeredWindowAttributes(docked,&colorKey,&afterAlpha,&layeredFlags));
        CHECK(afterAlpha>=beforeAlpha&&afterAlpha-beforeAlpha<=47);
        cove::UpdatePins(true);
        m.coveMotion=priorMotion;
        sys::SaveText(L"CovePinPlacement1",priorPlacement);
        sys::SaveNum(L"CovePinDock1",priorDock);m.reduceMotion=priorReduce;
        m.coveMessage.clear();
        int frames = 0;
        auto visit = [&](int id) {
            m.covePage = id;
            win->Repaint();
            ULONGLONG until = GetTickCount64() + 800;
            while (GetTickCount64() < until) {
                MSG msg;
                while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
                    TranslateMessage(&msg);
                    DispatchMessageW(&msg);
                }
                if (win->NeedsFrame()) {
                    auto wait = win->FrameWait();
                    if (!wait || WaitForSingleObject(wait, 20) == WAIT_OBJECT_0) {
                        win->Frame();
                        ++frames;
                    }
                } else
                    Sleep(5);
            }
            return m.covePage == -1;
        };
        auto hitBounds = [&] {
            RECT bounds{};
            HRGN r = CreateRectRgn(0, 0, 0, 0);
            bool valid = r && GetWindowRgn(win->Hwnd(), r) != ERROR && GetRgnBox(r, &bounds) != NULLREGION;
            if (valid) {
                int x = (bounds.left + bounds.right) / 2;
                valid = !!PtInRegion(r, x, bounds.bottom / 2) &&
                        !PtInRegion(r, bounds.left + 1, bounds.bottom - 2) && !PtInRegion(r, x, bounds.bottom + 1);
            }
            if (r) DeleteObject(r);
            return valid ? bounds : RECT{};
        };
        CHECK(visit(M::kPgHome));
        CHECK(DrawerChecks::RapidLyrics(*win)==0);
        CHECK(DrawerChecks::InstantTabs(*win)==0);
        CHECK(visit(M::kPgHome));
        auto home = hitBounds();
        CHECK(home.bottom > 0);
        // Real native cursor is kept in the common header throughout geometry
        // comparisons, rather than letting the runner's default pointer land
        // in a portion intentionally removed by a compact tray.
        RECT screen{};CHECK(GetWindowRect(win->Hwnd(),&screen));
        CHECK(SetCursorPos(screen.left+(home.left+home.right)/2,screen.top+24));
        CHECK(visit(M::kPgToday));
        auto today = hitBounds();
        printf("Window regions %ld x %ld and %ld x %ld pixels\n", home.right - home.left, home.bottom, today.right - today.left, today.bottom);
        CHECK(EqualRect(&home,&today)); // all ordinary tabs use dashboard height
        CHECK(visit(M::kPgControls));
        auto controls = hitBounds();
        CHECK(EqualRect(&today, &controls));
        CHECK(!IsWindowVisible(compact));
        // Side rails widen the tray but retain the same height and common anchor.
        m.sideNav=1;
        CHECK(visit(M::kPgClassic));
        auto sideBounds=hitBounds();
        CHECK(sideBounds.bottom==home.bottom && sideBounds.top==home.top);
        CHECK(sideBounds.right-sideBounds.left > home.right-home.left);
        CHECK(std::abs((sideBounds.left+sideBounds.right)-(home.left+home.right)) <= 2);
        CHECK(visit(M::kPgControls));
        auto sideControls=hitBounds();
        CHECK(sideControls.left==sideBounds.left && sideControls.right==sideBounds.right);
        CHECK(sideControls.top==sideBounds.top && sideControls.bottom==today.bottom);
        CHECK(visit(M::kPgClassic));
        auto sideAgain=hitBounds();
        CHECK(EqualRect(&sideBounds,&sideAgain));
        m.sideNav=0;
        CHECK(visit(M::kPgHome));
        auto restored=hitBounds();
        if(!EqualRect(&home,&restored)) printf("Side rail return: home=(%ld,%ld,%ld,%ld), restored=(%ld,%ld,%ld,%ld)\n",home.left,home.top,home.right,home.bottom,restored.left,restored.top,restored.right,restored.bottom);
        CHECK(EqualRect(&home,&restored));
        m.toolTab=M::kTabFocus;
        CHECK(visit(M::kPgTools));
        auto focusBounds=hitBounds();
        DrawerChecks::Geometry(*win,focusBounds);
        CHECK(EqualRect(&focusBounds,&home));
        CHECK(focusBounds.right-focusBounds.left==home.right-home.left);
        m.StartFocus(25,5);
        CHECK(visit(M::kPgTools));
        auto runningBounds=hitBounds();
        CHECK(EqualRect(&focusBounds,&runningBounds));
        m.StopFocus();
        CHECK(visit(M::kPgHome));
        auto afterTool=hitBounds();
        CHECK(EqualRect(&home,&afterTool));
        for (int id : m.pages) CHECK(visit(id));
        CHECK(visit(M::kPgHome));
        {
            const auto priorTodos=m.todos;
            m.todos.clear();
            m.field=M::kFieldTodo;m.fieldEdit.clear(); // offscreen fixture activated actual field; exercise HWND keyboard routing here
            for(auto ch:std::wstring(L"Drawer task"))SendMessageW(win->Hwnd(),WM_CHAR,ch,1);
            CHECK(m.fieldEdit==L"Drawer task");
            SendMessageW(win->Hwnd(),WM_KEYDOWN,VK_RETURN,1);
            CHECK(m.todos.size()==1&&m.todos[0].text==L"Drawer task"&&m.field==M::kFieldTodo);
            for(auto ch:std::wstring(L"Discard draft"))SendMessageW(win->Hwnd(),WM_CHAR,ch,1);
            SendMessageW(win->Hwnd(),WM_KEYDOWN,VK_ESCAPE,1);
            CHECK(m.todos.size()==1&&m.field==M::kFieldNone&&m.fieldEdit.empty());
            m.todos=priorTodos;m.SaveTodos();
        }
        CHECK(visit(M::kPgFind));
        if(m.field!=M::kFieldCommand)CHECK(DrawerChecks::FocusFindByClick(*win)==0);
        CHECK(m.field == M::kFieldCommand && GetForegroundWindow()==win->Hwnd());
        for (auto ch : std::wstring(L"timer 47s"))
            SendMessageW(win->Hwnd(), WM_CHAR, ch, 1);
        CHECK(m.fieldEdit == L"timer 47s");
        SendMessageW(win->Hwnd(), WM_KEYDOWN, VK_RETURN, 1);
        CHECK(m.timerOn && m.TimerSeconds() == 47 && m.toolTab == M::kTabTimer);
        m.StopTimer();
        CHECK(frames > 6);
        cove::UpdatePins(true);
        for (int i = 0; i < 6; i++)
            CHECK(!cove::HasPin(i));
        printf("Window opened, four tabs visited in %d frames\n", frames);
        CHECK(DrawerChecks::FindOutside(*win)==0);
        CHECK(DrawerChecks::CycleResources(*win)==0);
        const bool oldHideFull=cfg.hideFull;cfg.hideFull=false;
        CHECK(DrawerChecks::InitialTabWindow(*win)==0);
        CHECK(DrawerChecks::QuickShelfWindow(*win)==0);
        CHECK(DrawerChecks::MotionWindow(*win)==0);
        cfg.hideFull=oldHideFull;
    }
    puts("Cove native checks passed");
    return 0;
}
static int RadioReadOnlyTest() {
    struct Snapshot {bool wifi=false,bt=false,wifiOn=false,btOn=false,ok=false;};
    auto query=[] {
        Snapshot out;
        std::thread t([&] {
            try {
                winrt::init_apartment();
                using namespace winrt::Windows::Devices::Radios;
                {
                    auto entries=Radio::GetRadiosAsync().get();
                    for(auto const& r:entries) {
                        if(r.Kind()==RadioKind::WiFi) {
                            out.wifi=true;
                            out.wifiOn=out.wifiOn||r.State()==RadioState::On;
                        } else if(r.Kind()==RadioKind::Bluetooth&&!out.bt) {
                            out.bt=true;out.btOn=r.State()==RadioState::On;
                        }
                    }
                    out.ok=true;
                }
                winrt::uninit_apartment();
            }catch(...) {}
        });
        t.join();return out;
    };
    auto expected=query();CHECK(expected.ok&&(expected.wifi||expected.bt));
    sys::Radios radio;
    radio.Start(nullptr,0);
    auto deadline=GetTickCount64()+6000;
    while((radio.HasWifi()!=expected.wifi||radio.HasBt()!=expected.bt)&&GetTickCount64()<deadline)Sleep(10);
    auto match=[&](const Snapshot& s) {
        return s.ok&&radio.HasWifi()==s.wifi&&radio.HasBt()==s.bt&&
            (!s.wifi||radio.WifiOn()==s.wifiOn)&&(!s.bt||radio.BtOn()==s.btOn);
    };
    CHECK(match(expected));
    for(int i=0;i<30;++i){radio.SetDemand(true);Sleep(5);radio.SetDemand(false);Sleep(5);}
    radio.SetDemand(true);Sleep(400);
    CHECK(match(query()));
    radio.SetDemand(false);Sleep(500);
    CHECK(match(expected));
    printf("Radio readonly: startup, 30 rapid reopen cycles, active refresh and closed cache verified. No radio state was changed.\n");
    return 0;
}
namespace sys {
struct DeskDemandChecks {
    static int Run() {
        Desk d; DeskEngine engine;
        CHECK(!engine.NeedsSessions(d));
        d.groups.emplace_back();
        CHECK(!engine.NeedsSessions(d)); // an empty persisted group is not active
        d.groups[0].muted = true; d.groups[0].ducks=true;
        CHECK(!engine.NeedsSessions(d)); // no assigned app, no audio effect
        d.groups[0].apps.push_back(L"synthetic-unassigned-test.exe");
        CHECK(engine.NeedsSessions(d));
        d.groups[0].apps.clear();
        CHECK(!engine.NeedsSessions(d));
        engine.written.emplace(L"synthetic",0.25f);
        CHECK(engine.NeedsSessions(d)); engine.written.clear();
        engine.mutedByUs.insert(L"synthetic");
        CHECK(engine.NeedsSessions(d)); engine.mutedByUs.clear();
        engine.routedByUs.insert(L"synthetic");
        CHECK(engine.NeedsSessions(d)); engine.routedByUs.clear();
        CHECK(!engine.NeedsSessions(d));
        printf("Mixer demand policy: passed (empty, assigned, pending cleanup)\n");
        return 0;
    }
};
}
int main(int argc, char **argv) {
    HR(OleInitialize(nullptr));
    CHECK(verification::Start());
    CHECK(gfx::Init(L"fonts"));
    CHECK(sys::DeskDemandChecks::Run()==0);
    if(argc>1&&strcmp(argv[1],"--mixer-demand")==0){gfx::Shutdown(); OleUninitialize();return 0;}
    int rc=0;
    if(argc>1&&strcmp(argv[1],"--radio-readonly")==0)rc=RadioReadOnlyTest();
    else if(argc>1&&strcmp(argv[1],"--find-landing")==0)rc=DrawerChecks::FindLandingChecks();
    else if(argc>1&&strcmp(argv[1],"--find-offscreen")==0)rc=DrawerChecks::FindOffscreen();
    else if(argc>1&&(strcmp(argv[1],"--floating-reveal")==0||strcmp(argv[1],"--floating-reveal-cursor")==0)){
        Config cfg;cfg.hideFull=false;cfg.gpuIdleSec=0;
        auto m=std::make_unique<Model>(cfg);m->newsDue=false;m->tourNext=0;m->contextualIsland=true;
        m->contextPin=m->pillDesk=1; // independent of the current external foreground
        auto drawer=std::make_unique<Drawer>(cfg,*m);
        const int oldHud=m->hud;m->hud=1;
        CHECK(drawer->Create(GetModuleHandleW(nullptr)));
        CHECK(DrawerChecks::Anchors(*drawer)==0);
        m->hud=oldHud;drawer->Welcome();
        rc=DrawerChecks::FloatingReveal(*drawer,strcmp(argv[1],"--floating-reveal-cursor")==0);
    }
    else if(argc>1&&strcmp(argv[1],"--internal-completion")==0){
        Config cfg;cfg.hideFull=false;
        auto m=std::make_unique<Model>(cfg);m->newsDue=false;m->tourNext=0;m->contextualIsland=true;
        auto drawer=std::make_unique<Drawer>(cfg,*m);
        CHECK(drawer->Create(GetModuleHandleW(nullptr)));
        rc=DrawerChecks::InternalCompletion(*drawer);
    }
    else if(argc>1&&strcmp(argv[1],"--launch-text")==0){
        Config cfg;cfg.hideFull=false;
        auto m=std::make_unique<Model>(cfg);m->newsDue=false;m->tourNext=0;m->contextualIsland=true;
        auto drawer=std::make_unique<Drawer>(cfg,*m);
        CHECK(drawer->Create(GetModuleHandleW(nullptr)));
        rc=DrawerChecks::LaunchTextInteraction(*drawer);
    }
    else if(argc>1&&strcmp(argv[1],"--find-interaction")==0){
        Config cfg;cfg.hideFull=false;
        auto m=std::make_unique<Model>(cfg);m->newsDue=false;m->tourNext=0;m->contextualIsland=true;
        auto drawer=std::make_unique<Drawer>(cfg,*m);
        CHECK(drawer->Create(GetModuleHandleW(nullptr)));
        rc=DrawerChecks::FindLaunchInteraction(*drawer);
    }else rc=Exercise(argc > 1 && strcmp(argv[1], "--window") == 0);
    gfx::Shutdown();
    OleUninitialize();
    return rc;
}

