// Arranging the desktop pill, as a phone's lock screen: the desktop comes up behind it and everything is moved with the mouse, on the pill itself.
#include "deskpill.h"
#include "editor_context_policy.h"
#include "cove_logic.h"

#include "pages.h"

#include <algorithm>
#include <iterator>
#include <cmath>

#include "faces.h"
#include "glyphs.h"
#include "page_sheet.h"

namespace {

constexpr float kLenMin = 90, kThickMin = 24, kThickMax = 56;
constexpr float kGapMin = 4, kGapMax = 120, kStickAt = 8; // nearer the edge than this it sticks
constexpr float kMidPull = 14; // the edge's middle holds a drag this far out
constexpr float kLenPull = 9; // natural lengths hold it this far out
constexpr float kThickPull = 1.6f;
constexpr float kOtherEdge = 60; // how much nearer another edge must be to go over to it
constexpr float kGripLen = 15, kGripThick = 12; // reach of the handles from the pill's outline
constexpr float kPullOff = 34; // an item dragged this far off the pill is out
constexpr float kMidZone = 26; // an item held this close to the pill's middle takes the middle
constexpr float kBarW = 480, kBarPad = 12, kChipH = 32, kDragStart = 6;
constexpr float kEdgeSpare = 24; // the longest it gets leaves this of its edge
constexpr float kBackRate = 9, kFollow = 22, kTurn = 13;
constexpr float kShakeRate = 7, kShakeReach = 7;
constexpr float kBackFrom = 1.05f; // the wallpaper settles from a little closer

constexpr int kAll[] = {Model::kDMark, Model::kDClock, Model::kDDate, Model::kWWeather, Model::kDMusic, Model::kDLyrics, Model::kDCover, Model::kDBars, Model::kDTimer, Model::kDVolume, Model::kDWifi, Model::kWCpu, Model::kWGpu, Model::kWRam, Model::kWNet, Model::kWDisk, Model::kWBattery, Model::kDBtBattery, Model::kWWork, Model::kWLang, Model::kWTitle, Model::kWMarket, Model::kDScore, Model::kDRecord, Model::kDNext,Model::kDTasks,Model::kDDueTask,Model::kDBatTime,Model::kDStatus};

constexpr float kTileH = 42, kTileGap = 6, kTileR = 11;
constexpr float kCurveOffset = 14;
float CurveX(float half) { return (std::max)(half - 24, 32.0f); }
int Columns(float w) { return w >= 430 ? 3 : 2; }

int ItemIcon(int kind) { // a tile's mark: always the same, whatever the item shows right now
    switch (kind) {
    case Model::kDNext: return glyph::Meeting;
    case Model::kDTasks: return glyph::Box;
    case Model::kDDueTask: return glyph::Calendar;
    case Model::kDBatTime: return glyph::Battery;
    case Model::kDStatus: return glyph::Bell;
    case Model::kDRecord: return glyph::Pad;
    case Model::kDBtBattery: return glyph::Bluetooth;
    case Model::kDClock: return glyph::Schedule;
    case Model::kDDate: return glyph::Calendar;
    case Model::kWWeather: return glyph::PartlyDay;
    case Model::kDMusic: return glyph::Music;
    case Model::kDLyrics: return glyph::Lyrics;
    case Model::kDCover: return glyph::Image;
    case Model::kDBars: return glyph::Bars;
    case Model::kDTimer: return glyph::Timer;
    case Model::kDVolume: return glyph::VolumeUp;
    case Model::kDWifi: return glyph::Wifi;
    case Model::kWCpu: return glyph::Cpu;
    case Model::kWGpu: return glyph::Gpu;
    case Model::kWRam: return glyph::Ram;
    case Model::kWNet: return glyph::Lan;
    case Model::kWDisk: return glyph::Disk;
    case Model::kWBattery: return glyph::Battery;
    case Model::kWWork: return glyph::Workspaces;
    case Model::kWLang: return glyph::Translate;
    case Model::kWTitle: return glyph::Window;
    case Model::kWMarket: return glyph::Trend;
    case Model::kDScore: return glyph::Trophy;
    default: return glyph::Sparkle;
    }
}

const wchar_t* ItemHint(int kind) { // what a tile does, under the tiles while it's hovered
    switch (kind) {
    case Model::kDTasks: return L"Remaining tasks; hidden when everything is done";
    case Model::kDDueTask: return L"Next dated unfinished task, without its private title";
    case Model::kDBatTime: return L"Windows battery-time estimate, when available";
    case Model::kDStatus: return L"Camera, microphone, low battery or connection status when relevant";
    case Model::kDNext: return L"Your next event, from an hour before. Click it to join its call, from 10 minutes before until the end";
    case Model::kDRecord: return L"While a game is recorded: a red dot, and Clip saved when you keep one. Click it to save a clip";
    case Model::kDBtBattery: return L"Your connected Bluetooth devices' battery, the lowest first";
    case Model::kDMark: return L"The Cove wave";
    case Model::kDClock: return L"The time. Drop any item on the pill's middle to put it there";
    case Model::kDDate: return L"The day and the date";
    case Model::kWWeather: return L"The temperature and the sky where you are";
    case Model::kDMusic: return L"The song playing. A long title trims to fit";
    case Model::kDLyrics: return L"Shows the sung line; works even when Music is hidden";
    case Model::kDCover: return L"The song's cover art";
    case Model::kDBars: return L"Small bars that move with the music";
    case Model::kDTimer: return L"A timer, stopwatch or focus session, while one runs";
    case Model::kDVolume: return L"The volume";
    case Model::kDWifi: return L"Whether you're online. The network's name stays off the desktop";
    case Model::kWCpu: return L"How busy the processor is";
    case Model::kWGpu: return L"How busy the graphics card is";
    case Model::kWRam: return L"How much memory is in use";
    case Model::kWNet: return L"Download and upload speed";
    case Model::kWDisk: return L"How full the system drive is";
    case Model::kWBattery: return L"The battery's charge";
    case Model::kWWork: return L"The workspace you're on";
    case Model::kWLang: return L"The keyboard language";
    case Model::kWTitle: return L"The window you're in. Only over apps";
    case Model::kWMarket: return L"The S&P 500's day";
    case Model::kDScore: return L"Live and recent scores from your sports widget. Scroll over it for the next game";
    default: return L"";
    }
}

// The runtime owns the centre media lane and active timer lane. All other
// items use their saved order on either side of the clock or invisible pivot.
bool FixedItem(int k) {
    return k==Model::kDClock||k==Model::kDMusic||k==Model::kDLyrics||
           k==Model::kDCover||k==Model::kDBars||k==Model::kDTimer||k==Model::kDLayoutPivot;
}
auto Pivot(std::vector<int>& items) {
    auto pivot=std::find(items.begin(),items.end(),Model::kDClock);
    if(pivot==items.end())pivot=std::find(items.begin(),items.end(),Model::kDLayoutPivot);
    if(pivot==items.end()){
        auto right=std::find_if(items.begin(),items.end(),[](int k){return k!=Model::kDDate&&k!=Model::kWWeather;});
        pivot=items.insert(right,Model::kDLayoutPivot);
    }
    return pivot;
}
const wchar_t* RoleLabel(int kind) {
    if(kind==Model::kDTimer)return L"Right · fixed";
    if(kind==Model::kDClock)return L"Clock · anchor";
    if(FixedItem(kind))return L"Media · fixed";
    return L"Left / right";
}
bool MoveItemKey(std::vector<int>& items,int kind,WPARAM key) {
    if(FixedItem(kind))return false;
    auto at=std::find(items.begin(),items.end(),kind);
    if(at==items.end())return false;
    const auto before=items;
    auto pivot=Pivot(items);
    at=std::find(items.begin(),items.end(),kind);
    const bool left=at<pivot;
    if(key==VK_UP||key==VK_DOWN){
        const bool toLeft=key==VK_UP;
        if(left==toLeft){items=before;return false;}
        items.erase(at);
        pivot=Pivot(items);
        items.insert(toLeft?pivot:items.end(),kind);
    }else{
        const int dir=key==VK_LEFT?-1:1;
        int index=(int)(at-items.begin())+dir;
        const int bound=(int)(pivot-items.begin());
        while(index>=0&&index<(int)items.size()&&index!=bound){
            if(!FixedItem(items[(size_t)index])){std::iter_swap(at,items.begin()+index);return true;}
            index+=dir;
        }
        items=before;return false;
    }
    return items!=before;
}

constexpr float kDefLen = 220, kDefThick = 36, kDefGap = 10;
constexpr float kSetMark = -1; // in an undo snapshot: between the desktop's set and the other one; no item is negative

float Pull(float v, float to, float reach) { return std::fabs(v - to) < reach ? to : v; }

}

std::vector<int> DeskPill::Offered() const {
    std::vector<int> out;
    bool sport = std::any_of(model.faceOn.begin(), model.faceOn.end(), [](int f) { // the score only with a sports widget on the board: its leagues are picked there
        std::string key = faces::Info(f).key;
        return key == "sport.scores" || key == "sport.fixtures";
    });
    for (int k : kAll)
        if ((!model.contextualIsland || k!=Model::kDRecord || model.GameEnabled()) && ((k!=Model::kDBatTime && k!=Model::kWBattery) || model.portable) && (k != Model::kWWork || model.tiler != sys::Tiler::kNone) && (k != Model::kWTitle || previewApps) && (k != Model::kDScore || sport)) out.push_back(k);
    return out;
}

void DeskPill::Edit(HMONITOR on, int from) {
    if (Editing() || !hwnd) return;
    const bool fromVisible=model.contextualIsland&&drawnOnce&&IsWindowVisible(hwnd)&&wantUp&&on==screen;
    const auto visiblePose=drawnPose;
    ClearQuick();
    if(model.contextualIsland&&!IsWindowVisible(hwnd))revealAfterFrame=true;
    finishRequest=-1;
    entryPending=model.contextualIsland;entrySubmitted=false;
    Measure(on); // the saved values, one last time
    editPlacementId=placementId; // a disconnected monitor never transfers its edited layout to its fallback screen
    model.WantDeskAudio(); // the volume and the visualizer are live in here too
    ++editRun;
    bool wantApps = from==Model::kEditFromApps || (from==Model::kEditFromLong && onApp && spec.apps);
    previewIdle=model.contextualIsland&&spec.split;
    widgetRow=0; tray=model.contextualIsland?2:0;trayRequest=scopeRequest=-1;sectionAlpha=1.f;
    bareDown = moved = midSnapped = magnetMid = midZone = false;
    ui.Unfocus();
    RegisterHotKey(hwnd, kKeys, MOD_NOREPEAT, VK_F2);
    editing = true; // from here the working copy rules
    wantUp = false;
    drag = Drag::None;
    previewApps = wantApps;
    model.deskPreview = wantApps ? 1 : 0; // it wears that tab's theme whatever is behind it now
    SyncItems();
    FitWindow();
    if (!entryPending&&!revealAfterFrame) ShowWindow(hwnd, SW_SHOWNOACTIVATE);
    RegisterHotKey(hwnd, kEscKey, 0, VK_ESCAPE); // taken by another app: Done and a click away still finish
    pose = fromVisible?visiblePose:Goal();
    intro = 0;
    inkDue = 0;
    if (onLook) onLook();
    inkAfterIntro = FillNow() == kFillClear;
    wallFor = 0;
    input = Input{};
    cursor = IDC_ARROW;
    Poke();
}

void DeskPill::SetPreview(bool apps) {
    previewApps = apps;
    widgetRow = 0;
    model.deskPreview = apps ? 1 : 0;
    SyncItems(); // the tab's own set, when it has one
    if (onLook) onLook();
    if (FillNow() == kFillClear) inkDue = lastFrame + 0.05;
    Poke();
}

void DeskPill::Studio(HMONITOR on) {
    if (Editing() || !hwnd) return;
    Measure(on);
    editing = studio = true;
    entryPending=model.contextualIsland;entrySubmitted=false;studioOpening=entryPending;
    if(entryPending&&!IsWindowVisible(hwnd))revealAfterFrame=true;
    finishRequest=-1;
    wantUp = false;
    drag = Drag::None;
    SetWindowLongPtrW(hwnd, GWL_EXSTYLE, GetWindowLongPtrW(hwnd, GWL_EXSTYLE) & ~(LONG_PTR)WS_EX_NOACTIVATE); // its search takes the keyboard
    FitWindow();
    if(!entryPending)ShowWindow(hwnd, SW_SHOW);
    RegisterHotKey(hwnd, kEscKey, 0, VK_ESCAPE);
    pose = Goal();
    intro = 0;
    inkDue = 0;
    inkAfterIntro = false;
    wallFor = 0;
    input = Input{};
    cursor = IDC_ARROW;
    model.studioOpen = model.studioKind == Model::kStudioWidgets;
    ++model.studioRun;
    model.SyncFaces(); // the panel's closed for this: what's on the board keeps fetching
    Poke();
}

void DeskPill::DrawStudio(const Theme& t) {
    constexpr float kScrim = 0.3f, kRise = 30;
    cursor = IDC_ARROW;
    canvas->Fill({-1, -1, MW + 1, MH + 1}, 0, Color{0, 0, 0, kScrim * intro});
    const float amount=model.contextualIsland?anim::SoftStep(intro):intro;
    bool fading = amount < 0.999f;
    if (fading) ctx->PushLayer(D2D1::LayerParameters1(D2D1::InfiniteRect(), nullptr, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE, D2D1::IdentityMatrix(), amount), nullptr);
    float rise = (1 - amount) * kRise, bottom = (work.bottom - monitor.top) / scale;
    // Translate the content without changing the available height; the
    // picker and its header must not reflow during their entrance/exit.
    PageCtx pc{ui, model, t, t, nullptr, nullptr, 1.0f, Rect(0, rise, MW, bottom)};
    if (model.studioKind == Model::kStudioTiles) DrawTileStudio(pc);
    else if (model.studioKind == Model::kStudioPages) DrawPageStudio(pc);
    else if (model.studioKind == Model::kStudioHome) DrawHomeStudio(pc);
    else {
        if(t.glass){pc.studioBlur=wallBlur.Get();pc.studioWall=WallRect();}
        DrawWidgetStudio(pc);
    }
    if (fading) ctx->PopLayer();
    if (editing && pc.wantClose) Finish();
}

History::Snap DeskPill::SpecSnap() const { // its place and size, both shapes, its bodies, then its items
    History::Snap s{(float)spec.edge, spec.pos, spec.apps ? 1.0f : 0, (float)spec.fill, (float)spec.fillApps, spec.desk ? 1.0f : 0, previewApps ? 1.0f : 0,
                    (float)DeskMid(), (float)AppsMid(), spec.hideNext ? 1.0f : 0, spec.appPos, spec.appAuto?1.f:0.f,spec.deskPinned?1.f:0.f,spec.appPinned?1.f:0.f}; // the middles sit in the head: kept out of the items, where -1 parts the two sets
    for (const Spec::Shape& sh : spec.shape) s.push_back(sh.len), s.push_back(sh.gap), s.push_back(sh.floats ? 1.0f : 0), s.push_back(sh.thick), s.push_back(sh.curve);
    for (int k : DeskSet()) s.push_back((float)k);
    s.push_back(kSetMark), s.push_back(spec.split ? 1.0f : 0); // then whether it splits, and the set for when not on desktop
    for (int k : AppsSet()) s.push_back((float)k);
    return s;
}

void DeskPill::SpecLoad(const History::Snap& s) {
    constexpr size_t kHead = 14, kPerShape = 5, kItems = kHead + 2 * kPerShape;
    if (s.size() < kItems) return;
    int deskMid = (int)s[7], appsMid = (int)s[8];
    spec.hideNext = s[9] > 0.5f;spec.appPos=s[10];spec.appAuto=s[11]>.5f;spec.deskPinned=s[12]>.5f;spec.appPinned=s[13]>.5f;
    spec.edge = (int)s[0], spec.pos = s[1], spec.apps = s[2] > 0.5f, spec.fill = (int)s[3], spec.fillApps = (int)s[4], spec.desk = s[5] > 0.5f;
    for (int i = 0; i < 2; ++i) {
        const float* f = &s[kHead + i * kPerShape];
        spec.shape[i] = {f[0], f[1], f[2] > 0.5f, f[3], f[4]};
    }
    std::vector<int> desk, apps;
    size_t i = kItems;
    for (; i < s.size() && s[i] != kSetMark; ++i) desk.push_back((int)s[i]);
    spec.split = i + 1 < s.size() && s[i + 1] > 0.5f;
    for (i += 2; i < s.size(); ++i) apps.push_back((int)s[i]);
    spec.items = itemsCtx == 0 ? desk : apps, spec.itemsOther = itemsCtx == 0 ? apps : desk; // into the context showing
    spec.mid = itemsCtx == 0 ? deskMid : appsMid, spec.midOther = itemsCtx == 0 ? appsMid : deskMid;
    SetPreview(s[6] > 0.5f);
    drag = Drag::None;
    ui.Wake();
}

void DeskPill::Commit() {
    // Missing app keys inherit desktop values on startup. Freeze both shapes together.
    auto num = [&](int& field, const wchar_t* key, int v) {
        if (field != v || sys::ReadNum(key, INT_MIN) != v) model.SetPref(field, key, v);
    };
    if(model.contextualIsland) {
        if(spec.edge!=model.Edge() && spec.edge!=model.haloEdge)
            num(model.edge,L"Edge",spec.edge);
        num(model.pillDesk,L"CoveDesktopPin",spec.deskPinned?1:0);
        num(model.contextPin,L"CovePinIsland",spec.appPinned?1:0);
        auto& appShape=spec.shape[1];
        auto independent=[&](int& field,const wchar_t* key,int live,int edited){
            if(field>=0||edited!=live||!previewApps)num(field,key,edited);
        };
        const bool perMonitor=model.monitorPlacement&&!editPlacementId.empty();
        if(perMonitor) model.SetMonitorIsland(editPlacementId,true,spec.appAuto?-1:(int)std::lround(appShape.len),(int)std::lround(spec.appPos));
        else if(!spec.appAuto||model.islandAppWidth>0)num(model.islandAppWidth,L"CoveAppWidth",spec.appAuto?0:(int)std::lround(std::clamp(appShape.len,360.f,800.f)));
        independent(model.islandAppHeight,L"CoveAppHeight",model.IslandHeightFor(true),(int)std::lround(appShape.thick));
        independent(model.islandAppCurve,L"CoveAppCurve",model.IslandCurveFor(true),(int)std::lround(appShape.curve));
        independent(model.islandAppGap,L"CoveAppGap",model.IslandGapFor(true),(int)std::lround(appShape.gap));
        independent(model.islandAppFloat,L"CoveAppFloat",model.IslandFloatFor(true),appShape.floats?1:0);
        independent(model.islandAppMaterial,L"CoveAppMaterial",model.IslandMaterialFor(true),spec.fillApps);
        if(!perMonitor)independent(model.islandAppPos,L"CoveAppPosition",model.IslandPositionFor(true),(int)std::lround(spec.appPos));
        if(!spec.split)independent(model.islandAppWidgetMask,L"CoveAppWidgets",Model::IslandMask(model.IslandLayout(true)),Model::IslandMask(AppsSet()));
        auto& shape=spec.shape[0];
        if(perMonitor)model.SetMonitorIsland(editPlacementId,false,(int)std::lround(shape.len),(int)std::lround(spec.pos));
        else num(model.islandWidth,L"CoveIslandWidth",(int)std::lround(std::clamp(shape.len,360.f,800.f)));
        num(model.islandHeight,L"CoveIslandHeight",(int)std::lround(std::clamp(shape.thick,30.f,48.f)));
        num(model.islandCurve,L"CoveIslandCurve",(int)std::lround(std::clamp(shape.curve,40.f,100.f)));
        num(model.islandGap,L"CoveIslandGap",(int)std::lround(std::clamp(shape.gap,4.f,40.f)));
        num(model.islandFloat,L"CoveIslandFloat",shape.floats?1:0);
        num(model.islandTint,L"CoveIslandTint",spec.fill==kFillGradient?1:0);
        num(model.islandMaterial,L"CoveIslandMaterial",spec.fill);
        if(!perMonitor)num(model.islandPos,L"CoveIslandPosition",(int)std::lround(spec.pos));
        num(model.islandCustom,L"CoveIslandAdvanced",spec.split?1:0);
        if(spec.split)model.SaveIslandItems(DeskSet(),AppsSet());
        else num(model.islandWidgetMask,L"CoveIslandWidgets",Model::IslandMask(DeskSet()));
        return; // leave old custom shapes, widgets and visibility untouched
    }
    if (previewApps) spec.apps = true;
    else spec.desk = true;
    if (!previewApps) num(model.pillDesk, L"PillDesktop", 1);
    num(model.deskCurve, L"DeskCurve", (int)std::lround(spec.shape[0].curve));
    num(model.deskCurveApps, L"DeskCurveApps", (int)std::lround(spec.shape[1].curve));
    num(model.deskEdge, L"DeskEdge", spec.edge);
    num(model.deskPos, L"DeskPos", (int)std::lround(spec.pos));
    num(model.deskLen, L"DeskLen", (int)std::lround(spec.shape[0].len));
    num(model.deskLenApps, L"DeskLenApps", (int)std::lround(spec.shape[1].len));
    num(model.deskThick, L"DeskThick", (int)std::lround(spec.shape[0].thick));
    num(model.deskThickApps, L"DeskThickApps", (int)std::lround(spec.shape[1].thick));
    num(model.deskGap, L"DeskGap", (int)std::lround(spec.shape[0].gap));
    num(model.deskGapApps, L"DeskGapApps", (int)std::lround(spec.shape[1].gap));
    num(model.deskFloat, L"DeskFloat", spec.shape[0].floats ? 1 : 0);
    num(model.deskFloatApps, L"DeskFloatApps", spec.shape[1].floats ? 1 : 0);
    num(model.deskApps, L"DeskApps", spec.apps ? 1 : 0);
    num(model.deskPill, L"DeskPill", spec.desk ? 1 : 0);
    num(model.deskFill, L"DeskFill", spec.fill);
    num(model.deskFillApps, L"DeskFillApps", spec.fillApps);
    if (model.deskItems != DeskSet()) model.SetDeskItems(DeskSet());
    num(model.deskSplit, L"DeskSplit", spec.split ? 1 : 0);
    if (spec.split && model.deskItemsApps != AppsSet()) model.SetDeskItemsApps(AppsSet());
    num(model.deskNextHide, L"DeskNextHide", spec.hideNext ? 1 : 0);
    num(model.deskMid, L"DeskMid", DeskMid());
    num(model.deskMidApps, L"DeskMidApps", spec.split ? AppsMid() : DeskMid()); // not split: one set, one middle
}

void DeskPill::Preview() {
    if (previewApps) spec.apps = true;
    else spec.desk = true;
    ui.Wake();
    Poke();
}

void DeskPill::Finish(bool save) {
    if (!editing) return;
    if(entryPending){finishRequest=save?1:0;Poke();return;}
    if (studio) {
        model.faceSearch = false;model.textFocusSuspended=false;model.ResetTextEdit();
        input = Input{}; // a last click can't land on what's fading
    } else {
        if(model.contextualIsland){exitSpec=spec;exitItemsCtx=itemsCtx;exitPreviewApps=previewApps;exitPreviewIdle=previewIdle;}
        if (save) Commit();
        UnregisterHotKey(hwnd, kKeys);
        ui.Keyboard(false);
        ui.Unfocus();
        SetWindowLongPtrW(hwnd, GWL_EXSTYLE, GetWindowLongPtrW(hwnd, GWL_EXSTYLE) | WS_EX_NOACTIVATE);
    }
    UnregisterHotKey(hwnd, kEscKey);
    if (GetCapture() == hwnd) ReleaseCapture();
    drag = Drag::None;
    editing = false;
    leaving = true;
    trayRequest=scopeRequest=-1;
    finishRequest=-1;
    if(model.contextualIsland&&!studio){input={};ui.Forget();}
    if(model.contextualIsland&&!studio){
        // The whole-screen edit surface remains until the restored pose settles.
        // Discard unsaved draft before that motion, not after the surface shrinks.
        previewIdle=false;previewApps=onApp;model.deskPreview=-1;
        Measure(screen);relay=true;
    }
    cursor = IDC_HAND;
    Poke();
}

void DeskPill::Leave() {
    leaving = false;
    // The editor may have installed a larger region without changing the
    // compact polygon. Force the first restored frame to install its own
    // exact shape, even after an unchanged Done or Cancel.
    if(model.contextualIsland)lastRegion[0].x=LONG_MIN;
    exitSpec=Spec{};
    wallFor = 0;
    wall.Reset();
    wallBlur.Reset();
    if (spec.fill != kFillGlass && spec.fillApps != kFillGlass) wallSmall.Reset(); // kept for glass alone
    bool wasStudio = studio;
    if (studio) {
        studio = false;
        SetWindowLongPtrW(hwnd, GWL_EXSTYLE, GetWindowLongPtrW(hwnd, GWL_EXSTYLE) | WS_EX_NOACTIVATE);
        model.studioOpen = false;
        model.faceQuery.clear();
        model.SyncFaces();
    }
    model.deskPreview = -1;
    Measure(screen);
    shapeShift = false;
    rest = Goal();
    // Keep the visible island during contraction; FitWindow stages its replacement.
    FitWindow();
    input = Input{};
    if (wasStudio) { // nothing of the pill was showing: the drawer decides again
        appear = anim::Spring{};
        wantUp = false;
        if(model.contextualIsland)studioDoneAfterPresent=true;else if(onStudioDone)onStudioDone();
        return;
    }
    if (!(model.contextualIsland ? (model.pillDesk || model.contextPin) : (previewApps ? spec.apps : spec.desk && model.pillDesk))) {
        revealAfterFrame = false;
        appear = anim::Spring{};
        wantUp = false;
        if(model.contextualIsland)doneAfterPresent=true;else if(onDone)onDone();
        return;
    }
    appear.value = appear.target = 100; // the pill the editor just showed: no drop-in for what's already there
    appear.vel = 0;
    wantUp = true;
    if (FillNow() == kFillClear) inkDue = lastFrame + 0.2; // the real desktop again, not the editor's wallpaper
    if(model.contextualIsland)doneAfterPresent=true;else if(onDone)onDone(); // only after a valid compact frame
}

bool DeskPill::StepEdit(float dt) {
    bool calm = model.InstantMotion();
    const bool contextualEdit=model.contextualIsland&&!studio;
    bool moving = model.contextualIsland?cove::StepEditorControls(intro,editing,calm,dt):
        anim::Approach(intro,editing?1.f:0.f,calm?60.f:kBackRate,dt,.002f);
    if (inkAfterIntro && intro > 0.98f && (wall || !studio)) inkAfterIntro = false, inkDue = lastFrame + 0.05; // the wallpaper's up: what the ink will sit on
    if(contextualEdit&&editing){
        const bool pending=trayRequest>=0||scopeRequest>=0;
        if(cove::StepEditorSection(sectionAlpha,pending,calm,dt)){
            if(trayRequest>=0){tray=trayRequest;trayRequest=-1;if(tray==3)previewIdle=true;}
            if(scopeRequest>=0){const bool apps=scopeRequest!=0;scopeRequest=-1;SetPreview(apps);}
            ui.Wake();
        }
        moving=moving||pending||sectionAlpha<1.f;
    }
    Pose g = Goal();
    if(contextualEdit&&calm){pose=g;return moving;}
    float rate = calm ? 200.0f : kFollow;
    moving = anim::Approach(pose.ax, g.ax, rate, dt, 0.02f) || moving;
    moving = anim::Approach(pose.ay, g.ay, rate, dt, 0.02f) || moving;
    moving = anim::Approach(pose.len, g.len, rate, dt, 0.02f) || moving;
    moving = anim::Approach(pose.thick, g.thick, rate, dt, 0.02f) || moving;
    moving = anim::Approach(pose.curve, g.curve, rate, dt, 0.1f) || moving;
    moving = anim::Approach(pose.flat, g.flat, calm ? 200.0f : kTurn, dt, 0.004f) || moving;
    moving = anim::Approach(pose.angle, g.angle, calm ? 200.0f : kTurn, dt, 0.02f) || moving;
    if (shake > 0.001f) {
        moving = anim::Approach(shake, 0, kShakeRate, dt, 0.002f) || moving;
        float wob = std::sin(shake * 18) * shake * kShakeReach, a = pose.angle * 3.14159265f / 180;
        pose.ax += std::cos(a) * wob * dt * 60, pose.ay += std::sin(a) * wob * dt * 60;
    }
    return moving;
}

void DeskPill::DrawBackdrop() {
    float k = kBackFrom + (1 - kBackFrom) * anim::EaseOut(intro); // the desktop comes forward, then settles
    ctx->SetTransform(D2D1::Matrix3x2F::Scale(k, k, {MW / 2, MH / 2}));
    canvas->Fill({-1, -1, MW + 1, MH + 1}, 0, wallColor.Alpha(intro));
    if (wall) ctx->DrawBitmap(wall.Get(), WallRect(), intro, D2D1_INTERPOLATION_MODE_LINEAR);
    ctx->SetTransform(D2D1::Matrix3x2F::Identity());
}

void DeskPill::DrawGuides(const Theme& t) {
    Canvas& c = *canvas;
    float lo, hi;
    Span(spec.edge, lo, hi);
    Color line = t.accentHi.Alpha(0.9f);
    if (drag == Drag::Item && midZone) { // an item over the pill's middle: the same tick, at the pill's own middle
        float at = lo + EditPosition() / 1000 * (hi - lo);
        if (spec.edge == 0) c.Line({at, 2}, {at, 20}, line, 2);
        else if (spec.edge == 1) c.Line({2, at}, {20, at}, line, 2);
        else c.Line({MW - 2, at}, {MW - 20, at}, line, 2);
        return;
    }
    if (drag != Drag::Move) return;
    float mid = (lo + hi) / 2;
    if (magnetMid) { // held at the middle: a short tick says so
        if (spec.edge == 0) c.Line({mid, 2}, {mid, 20}, line, 2);
        else if (spec.edge == 1) c.Line({2, mid}, {20, mid}, line, 2);
        else c.Line({MW - 2, mid}, {MW - 20, mid}, line, 2);
    }
    Color glow = t.accent.Alpha(0.55f); // the edge it belongs to
    if (spec.edge == 0) c.Line({12, 1}, {MW - 12, 1}, glow, 2);
    else if (spec.edge == 1) c.Line({1, lo + 12}, {1, hi - 12}, glow, 2);
    else c.Line({MW - 1, lo + 12}, {MW - 1, hi - 12}, glow, 2);
}

void DeskPill::DrawGrips(const Theme& t) {
    Canvas& c = *canvas;
    if (!body) return;
    D2D1_POINT_2F m = ToLocal(pose, input.mouse);
    float half = pose.len / 2, th = pose.thick;
    bool overBar = Inside(BarRect(), input.mouse);
    bool onCurve = !overBar && std::fabs(m.x - CurveX(half)) < 10 && std::fabs(m.y - th - kCurveOffset) < 10;
    bool onEnd = !overBar && std::fabs(std::fabs(m.x) - half) < kGripLen && m.y > -6 && m.y < th + 6;
    bool onThick = !overBar && std::fabs(m.x) < 34 && m.y > th - 2 && m.y < th + kGripThick + 8;
    bool inside = !overBar && std::fabs(m.x) < half && m.y > 0 && m.y < th;
    float e = ui.Smooth(Ui::Id("dk.grip.end"), drag == Drag::Len ? 1.0f : onEnd ? 0.6f : 0, 18), v = ui.Smooth(Ui::Id("dk.grip.th"), drag == Drag::Thick ? 1.0f : onThick ? 0.6f : 0, 18);
    c.Target()->SetTransform(Local(pose));
    c.StrokeGeo(body.Get(), t.accentHi.Alpha(0.75f), 1.5f); // it's picked up: an outline
    if(model.contextualIsland&&spec.split&&previewIdle&&tray==3){
        if(drag==Drag::Item&&moved&&!offPill){
            const bool left=m.x<0;
            const float laneW=(std::max)(8.f,half-18.f);
            c.Fill(Rect(left?-half+6:12.f,2.f,laneW,th-4.f),4.f,t.accent.Alpha(.16f));
            float insert=left?-half+8.f:10.f;
            for(const auto& slot:placed)if(slot.kind==dragKind){insert=slot.x;break;}
            c.Line({insert,3.f},{insert,th-3.f},t.accentHi,2.5f);
        }
        c.Text(L"LEFT",Rect(-half+12,-18,54,16),Weight::Medium,10,t.textDim);
        c.Text(L"CENTRE",Rect(-32,-18,64,16),Weight::Medium,10,t.textDim,Align::Center);
        c.Text(L"RIGHT",Rect(half-66,-18,54,16),Weight::Medium,10,t.textDim,Align::Right);
    }
    Color grip{1, 1, 1, 1}, edge{0, 0, 0, 0.35f};
    float gh = th * 0.42f + 5 * e;
    for (float s : {-1.0f, 1.0f}) { // its two ends
        D2D1_RECT_F r = Rect(s * (half + 7) - 2.5f, th / 2 - gh / 2, 5, gh);
        c.Fill(Inset(r, -1, -1), 3.5f, edge);
        c.Fill(r, 2.5f, grip);
    }
    c.Dot({CurveX(half), th + kCurveOffset}, 6, edge);
    c.Dot({CurveX(half), th + kCurveOffset}, onCurve || drag == Drag::Curve ? 6.f : 4.5f, t.accentHi);
    float gw = 26 + 12 * v;
    D2D1_RECT_F r = Rect(-gw / 2, th + 6, gw, 5); // its thickness
    c.Fill(Inset(r, -1, -1), 3.5f, edge);
    c.Fill(r, 2.5f, grip);
    c.Target()->SetTransform(D2D1::Matrix3x2F::Translation(-view.x, -view.y));
    if (drag == Drag::None) {
        bool across = spec.edge != 0; // on a side the pill's length runs up and down
        cursor = onCurve ? IDC_SIZENWSE : onEnd ? (across ? IDC_SIZENS : IDC_SIZEWE) : onThick ? (across ? IDC_SIZEWE : IDC_SIZENS) : inside ? IDC_SIZEALL : IDC_ARROW;
    }
}

D2D1_RECT_F DeskPill::BarRect() const {
    float w = (std::min)(model.contextualIsland?560.f:tray==3?620.f:kBarW, MW - 16);
    // Style and both widget inventories use the same shell, header and
    // viewport. Larger footprint only for unusually narrow displays.
    float h = model.contextualIsland?(w<380.f?310.f:280.f):
        tray==3?306.f:tray==1?242.f:tray==2?216.f:58.f;
    float y = spec.edge == 0 ? pose.ay + pose.thick + 32 : pose.ay - h / 2;
    float x = spec.edge == 0 ? pose.ax - w / 2 : spec.edge == 1 ? pose.ax + pose.thick + 32 : pose.ax - pose.thick - 32 - w;
    float bottom = (work.bottom - monitor.top) / scale - 8;
    float top = (work.top - monitor.top) / scale + 8;
    // Small slide toward the island, paired with the control-group fade.
    if(model.contextualIsland&&!studio){const float travel=18.f*(1.f-anim::SoftStep(intro));if(spec.edge==0)y-=travel;else if(spec.edge==1)x-=travel;else x+=travel;}
    return Rect(std::clamp(x, 8.f, (std::max)(MW - w - 8, 8.f)), std::clamp(y, top, (std::max)(top, bottom - h)), w, h);
}

bool DeskPill::Seg(const Theme& t, const char* key, const D2D1_RECT_F& r, const wchar_t* const* names, int n, int& value) {
    int picked = sheet::Segmented(ui, t, key, r, names, n, value, true); // the same switch as settings', so it reads the same here
    if (picked < 0) return false;
    value = picked;
    return true;
}

void DeskPill::DrawBar(const Theme& t) {
    Canvas& c = *canvas;
    D2D1_RECT_F bar = BarRect();
    if(editing)hist.Sync(editRun, SpecSnap(), drag == Drag::None && !input.down); // a drag counts once it lands
    pressedOnBar = Inside(bar, input.down || input.pressed ? input.pressPos : input.mouse);
    w::Pop(c, t, bar, 20, model.contextualIsland?1.f:intro); // contextual controls fade as one layer
    float x = bar.left + kBarPad, right = bar.right - kBarPad, y = bar.top + (model.contextualIsland?48.f:56.f), width = right - x;
    const int visible = tray;
    DrawBarHead(t, bar);
    if ((!editing&&!(leaving&&model.contextualIsland)) || (!model.contextualIsland&&visible != tray)) return;
    if(model.contextualIsland){
        static const wchar_t* const contexts[]={L"Desktop",L"Over apps"};
        int context=previewApps?1:0;
        if(Seg(t,"dk.context.scope",Rect(x,y,(width-8)*.60f,28),contexts,2,context)){scopeRequest=context;ui.Wake();Poke();}
        static const wchar_t* const previewModes[]={L"Placement",L"Live"};
        int viewMode=previewIdle?0:1;
        if(Seg(t,"dk.context.preview",Rect(x+(width-8)*.60f+8,y,(width-8)*.40f,28),previewModes,2,viewMode)){previewIdle=viewMode==0;ui.Wake();Poke();}
        y+=36;
    }
    // RAII: every body return preserves clipping and input block state.
    struct BodyTransition {
        ID2D1DeviceContext* target;Ui& controls;bool layer,blocked;
        ~BodyTransition(){if(layer)target->PopLayer();controls.Block(blocked);}
    } bodyTransition{ctx.Get(),ui,model.contextualIsland&&sectionAlpha<.999f,ui.Blocked()};
    if(bodyTransition.layer)ctx->PushLayer(D2D1::LayerParameters1(D2D1::InfiniteRect(),nullptr,D2D1_ANTIALIAS_MODE_PER_PRIMITIVE,D2D1::IdentityMatrix(),sectionAlpha),nullptr);
    if(model.contextualIsland&&(trayRequest>=0||scopeRequest>=0))ui.Block(true);
    if (model.contextualIsland && tray!=3) {
        if(tray==1){
            int mask=Model::IslandMask(spec.items);
            c.Text(L"Clock stays • choose up to two idle widgets",Rect(x,y,width,20),Weight::Medium,12,t.text);
            y+=23;
            const int cols=width>=480.f?4:width>=350.f?3:2;
            const float cw=(width-static_cast<float>(cols-1)*6.f)/static_cast<float>(cols);
            for(int i=0;i<cove::kIslandWidgetCount;++i){
                int kind=Model::kIslandWidgetKinds[i];
                int bit=1<<i;
                bool on=(mask&bit)!=0;
                auto r=Rect(x+(i%cols)*(cw+6),y+(i/cols)*34,cw,30);
                auto hit=ui.Button(Ui::Id("dk.idle.widget",i),r);
                ui.Mark(Ui::Role::Toggle,on);ui.Name(Model::DeskItemName(kind),ItemHint(kind));
                c.Fill(r,8,on?t.accent.Alpha(.19f):hit.hover?t.cardHi:t.track);
                c.Stroke(r,8,on?t.accent.Alpha(.65f):t.hairTop,1);
                c.Icon(ItemIcon(kind),{r.left+16,r.top+16},16,on?t.accentHi:t.textDim);
                c.Text(Model::DeskItemName(kind),Rect(r.left+30,r.top,cw-54,30),Weight::Medium,12,t.text);
                c.Icon(on?glyph::BoxOn:glyph::Box,{r.right-14,r.top+16},15,on?t.accentHi:t.textDim);
                if(hit.clicked){
                    int next=cove::ToggleIslandWidget(mask,i);
                    if(next!=mask){spec.items=Model::IslandItems(next);Preview();}
                }
            }
            y+=static_cast<float>((cove::kIslandWidgetCount+cols-1)/cols)*34.f+5.f;
            c.Text(L"Media follows Features settings. Full catalog controls media per layout.",Rect(x,y,width,22),Weight::Regular,11,t.textDim);
            const float footer=bar.bottom-38.f;
            if(BarButton(t,"dk.widget.reset",Rect(x,footer,116,26),L"Reset widgets",false)){
                spec.items=Model::IslandItems(cove::kIslandWidgetDefault);Preview();
            }
            if(BarButton(t,"dk.full.catalog",Rect(right-125,footer,125,26),L"Full catalog",true)){
                spec.split=true;spec.mid=spec.midOther=Model::kMidAuto;trayRequest=3;widgetRow=0;previewIdle=true;
                // Add inherited media settings to the custom layout instead of losing them on conversion.
                for(bool apps:{false,true}){
                    auto& items=apps==previewApps?spec.items:spec.itemsOther;
                    for(int k:{Model::kDMusic,Model::kDLyrics,Model::kDCover,Model::kDBars})
                        if(model.IslandMediaSelected(apps,k)&&std::find(items.begin(),items.end(),k)==items.end())items.push_back(k);
                }
                Preview();
            }
            return;
        }
        auto& shape=Sh();
        static const wchar_t* const sizes[]={L"Compact",L"Balanced",L"Wide"};
        static const float widths[]={360.f,480.f,720.f};
        static const wchar_t* const heights[]={L"Slim",L"Standard",L"Tall"};
        static const float thickness[]={32.f,38.f,48.f};
        static const wchar_t* const holds[]={L"Attached",L"Floating"};
        static const wchar_t* const materials[]={L"Solid",L"Accent",L"Glass",L"Clear",L"Tint"};
        int size=shape.len<420?0:shape.len<600?1:2, h=shape.thick<35?0:shape.thick<43?1:2, hold=shape.floats?1:0, material=FillNow();
        if(Seg(t,"dk.size",Rect(x,y,width,28),sizes,3,size)){shape.len=widths[size];if(Ctx())spec.appAuto=false;Preview();}
        y+=34;
        if(Seg(t,"dk.height",Rect(x,y,width,28),heights,3,h)){shape.thick=thickness[h];Preview();}
        y+=34; float half=(width-8)/2;
        if(Seg(t,"dk.hold",Rect(x,y,half,28),holds,2,hold)){shape.floats=hold==1;Preview();}
        bool& pinned=Ctx()?spec.appPinned:spec.deskPinned;
        static const wchar_t* const visibility[]={L"Hover",L"Pinned"};
        int pin=pinned?1:0;
        if(Seg(t,"dk.pin",Rect(right-half,y,half,28),visibility,2,pin)){pinned=pin!=0;Preview();}
        y+=34;
        if(Seg(t,"dk.material",Rect(x,y,width,28),materials,5,material)){(Ctx()?spec.fillApps:spec.fill)=material;Preview();}
        y+=34;
        c.Text(std::to_wstring((int)std::lround(shape.len))+L" × "+std::to_wstring((int)std::lround(shape.thick))+L"  ·  Drag to position or resize",
            Rect(x+3,y,width-88,26),Weight::Regular,11.5f,t.textDim);
        if(BarButton(t,"dk.reset",Rect(right-80,y,80,26),L"Reset",false)){shape={360.f,10.f,false,38.f,100.f};(Ctx()?spec.fillApps:spec.fill)=kFillTheme;EditPosition()=500;if(Ctx())spec.appAuto=false;Preview();}
        return;
    }
    if (tray == 1 || tray==3) {
        if(tray==3){
            c.Text(previewIdle?L"Left / right: drag handles · Centre: media / clock · Timer: right":L"Live preview: inactive items disappear. Switch to Placement to arrange.",Rect(x,y,width-130,28),Weight::Regular,11,t.textDim);
            if(BarButton(t,"dk.import",Rect(right-120,y,120,28),L"Import previous",false)){
                spec.items=Model::CleanIslandItems(previewApps&&model.deskSplit?model.deskItemsApps:model.deskItems);
                Grow(spec.items);Preview();
            }
            y+=30;
        }
        std::vector<int> offered = Offered();
        if(offered.empty())return;
        const bool compact=tray==3;
        const float tileH=compact?38.f:kTileH,tileGap=compact?5.f:kTileGap;
        const int cols = Width(bar)>=600?4:Columns(Width(bar)), pageSize = cols * 3;
        const int rows = (static_cast<int>(offered.size()) + cols - 1) / cols;
        const int maxRow = (std::max)(0,rows-3);
        const float stride=tileH+tileGap;
        const auto viewport=Rect(x,y,width,3*stride-tileGap);
        // Show complete rows: no clipped controls can capture a drag or
        // disappear beneath the header. Each notch advances one row.
        if(drag==Drag::None && !input.down && !input.pressed){
            const float wheel=ui.Wheel(bar);
            if(wheel!=0){widgetRow+=wheel<0?1:-1;ui.NoteScroll(Ui::Id("dk.catalog.scroll")^0x7b8b1d31u);}
        }
        widgetRow=std::clamp(widgetRow,0,maxRow);
        const uint32_t rail=Ui::Id("dk.catalog.scroll")^0x7b8b1d31u;
        if(maxRow>0){
            float position=1.f-static_cast<float>(widgetRow)/static_cast<float>(maxRow);
            const float h=Height(viewport)-10.f;
            const float thumb=std::clamp(h*Height(viewport)/(static_cast<float>(rows)*stride-tileGap),18.f,h);
            if(ui.ScrollSlider(rail,Rect(viewport.right-9.f,viewport.top+5.f,9.f,h),position,position,thumb)){
                widgetRow=std::clamp(static_cast<int>(std::lround((1.f-position)*static_cast<float>(maxRow))),0,maxRow);
                ui.NoteScroll(rail);
            }
            ui.Name(L"Scroll widgets",std::to_wstring(widgetRow+1)+L" of "+std::to_wstring(maxRow+1));
        }
        const float available=width-(maxRow>0?13.f:0.f);
        float tw = (available - (cols - 1) * tileGap) / cols;
        int hinted = -1;
        const int first=widgetRow*cols;
        for (int n = 0; n < pageSize && first + n < static_cast<int>(offered.size()); ++n) {
            int kind = offered[first+n];
            auto r = Rect(x + (n % cols) * (tw + tileGap), y + (n / cols) * (tileH + tileGap), tw, tileH);
            uint32_t id = Ui::Id("dk.chip", kind);
            Ui::Hit h = ui.Button(id, r);
            bool on = std::find(spec.items.begin(), spec.items.end(), kind) != spec.items.end();
            ui.Mark(Ui::Role::Toggle, on);
            ui.Name(Model::DeskItemName(kind), std::wstring(RoleLabel(kind))+L". "+ItemHint(kind));
            if (h.hover || ui.Focused() == id) hinted = kind;
            float sel = ui.Smooth(id + 1, on ? 1.f : 0.f, 20), hov = ui.Smooth(id + 2, h.hover ? 1.f : 0.f, 20);
            const float radius=compact?8.f:kTileR;
            c.Fill(r,radius,t.track.Mix(t.accent,sel*(compact?.16f:1.f)).Mix(t.text,.07f*hov));
            if(compact&&sel>.001f)c.Stroke(r,radius,t.accent.Alpha(.6f*sel),1.f);
            Color fg=compact?t.text:t.text.Mix(t.onAccent,sel);
            c.Icon(ItemIcon(kind),{r.left+(compact?16.f:20.f),r.top+tileH/2},compact?16.f:18.f,compact?t.textDim.Mix(t.accentHi,sel):fg,on);
            const wchar_t* label = kind == Model::kDBtBattery ? L"BT battery" : Model::DeskItemName(kind);
            const float textX=compact?30.f:36.f,tail=compact?17.f:5.f;
            c.Text(label,Rect(r.left+textX,r.top+1,tw-textX-tail,19),Weight::Medium,12.f,fg);
            if(compact&&sel>.001f)c.Icon(glyph::Check,{r.right-9,r.top+10},10,t.accentHi.Alpha(sel));
            const wchar_t* role=RoleLabel(kind);
            if(on && !FixedItem(kind)){
                auto pivot=std::find(spec.items.begin(),spec.items.end(),Model::kDClock);
                if(pivot==spec.items.end())pivot=std::find(spec.items.begin(),spec.items.end(),Model::kDLayoutPivot);
                role=std::find(spec.items.begin(),spec.items.end(),kind)<pivot?L"Left · movable":L"Right · movable";
            }
            c.Text(role,Rect(r.left+textX,r.top+(compact?20.f:22.f),tw-textX-5.f,15),Weight::Regular,10.f,fg.Alpha(.80f));
            if (h.down && drag == Drag::None && !moved) {
                float dx = input.mouse.x - input.pressPos.x, dy = input.mouse.y - input.pressPos.y;
                if (dx * dx + dy * dy > kDragStart * kDragStart) {
                    // Toggle fixed-role items in the catalog; draggable widgets have real positions.
                    if(model.contextualIsland&&spec.split&&(kind==Model::kDClock||kind==Model::kDMusic||kind==Model::kDLyrics||kind==Model::kDCover||kind==Model::kDBars||kind==Model::kDTimer))continue;
                    if(model.contextualIsland&&spec.split)previewIdle=true;
                    drag = Drag::Item, dragKind = kind, moved = true, offPill = true;
                    std::erase(spec.items, kind);
                }
            }
            if (h.clicked && !moved) {
                if (on) {
                    if(model.contextualIsland&&spec.split&&kind==Model::kDClock){
                        auto at=std::find(spec.items.begin(),spec.items.end(),kind);
                        if(at!=spec.items.end())*at=Model::kDLayoutPivot;
                    }else std::erase(spec.items, kind);
                    if (spec.mid == kind) spec.mid = Model::kMidAuto;
                } else {
                    auto more = spec.items;
                    auto pivot=std::find(more.begin(),more.end(),Model::kDLayoutPivot);
                    if(model.contextualIsland&&spec.split&&kind==Model::kDClock&&pivot!=more.end())*pivot=kind;
                    else more.push_back(kind);
                    float lo, hi;
                    Span(spec.edge, lo, hi);
                    if (model.contextualIsland?more.size()>20+(std::find(more.begin(),more.end(),Model::kDLayoutPivot)!=more.end()?1u:0u):NeedAll(more)>hi-lo-kEdgeSpare) { shake = 1; ui.Wake(); continue; }
                    Grow(more);
                    spec.items = std::move(more);
                }
                Preview();
            }
        }
        sheet::Fades(ui,t,"dk.catalog.scroll",viewport,static_cast<float>(widgetRow)*stride,static_cast<float>(rows)*stride-tileGap);
        const float by = bar.bottom - (model.contextualIsland?34.f:40.f);
        c.Text(hinted < 0 ? L"Select or drag widgets into place; live items appear when relevant" : ItemHint(hinted),
               Rect(x + 4, by, width - 8, 30), Weight::Regular, 12, t.textDim);
    } else if (tray == 2) {
        static const wchar_t* const contexts[] = {L"Desktop", L"Over apps"};
        static const wchar_t* const holds[] = {L"Attached", L"Floating"};
        static const wchar_t* const fills[] = {L"Solid", L"Accent", L"Glass", L"Clear", L"Gradient"};
        int tab = previewApps ? 1 : 0;
        float half = (width - 8) / 2;
        if (Seg(t, "dk.tab", Rect(x, y, half, kChipH), contexts, 2, tab)) SetPreview(tab == 1), ui.Wake();
        auto& shape = Sh();
        int hold = shape.floats ? 1 : 0;
        if (Seg(t, "dk.hold", Rect(right - half, y, half, kChipH), holds, 2, hold)) {
            shape.floats = hold == 1;
            Preview();
        }
        y += 40;
        int& fill = Ctx() ? spec.fillApps : spec.fill;
        if (Seg(t, "dk.fill", Rect(x, y, width, kChipH), fills, 5, fill)) {
            if (fill == kFillClear) inkDue = lastFrame + .05;
            Preview();
        }
        y += 40;
        if (BarButton(t, "dk.split", Rect(x, y, half, kChipH), L"Separate widgets", spec.split)) {
            spec.split = !spec.split;
            if (spec.split && spec.itemsOther.empty()) spec.itemsOther = spec.items, spec.midOther = spec.mid;
            SyncItems();
            Preview();
        }
        ui.Mark(Ui::Role::Toggle, spec.split);
        if (Has(Model::kDNext)) {
            if (BarButton(t, "dk.nexthide", Rect(right - half, y, half, kChipH), L"Hide event titles", spec.hideNext))
                spec.hideNext = !spec.hideNext, Preview();
            ui.Mark(Ui::Role::Toggle, spec.hideNext);
        } else if (BarButton(t, "dk.reset", Rect(right - half, y, half, kChipH), L"Reset shape", false)) {
            shape = {kDefLen, kDefGap, false, kDefThick, 100};
            Grow(spec.items);
            Preview();
        }
        y += 40;
        auto dims = std::to_wstring((int)std::lround(pose.len)) + L" × " + std::to_wstring((int)std::lround(pose.thick))
                  + L"    Curve " + std::to_wstring((int)std::lround(shape.curve)) + L"%";
        c.Text(dims, Rect(x + 5, y, width - 10, 26), Weight::Medium, 13, t.text);
        if (width >= 370) c.Text(L"F2   Keyboard", Rect(right - 120, y, 114, 26), Weight::Regular, 12, t.textDim, Align::Right);
    }
    if (!input.down && !input.released) moved = false;
}

bool DeskPill::BarButton(const Theme& t, const char* key, const D2D1_RECT_F& r, const wchar_t* label, bool primary) {
    Canvas& c = *canvas;
    Ui::Hit h = ui.Button(Ui::Id(key), r);
    float hov = ui.Smooth(Ui::Id(key, 1), h.hover ? 1.0f : 0, 16);
    c.Fill(r, kChipH / 2, primary ? t.accent.Mix(t.accentHi, 0.3f * hov) : t.track.Mix(t.text, 0.07f * hov));
    ui.Name(label);
    c.Text(label, r, Weight::Medium, 13, primary ? t.onAccent : t.text, Align::Center);
    return h.clicked;
}

void DeskPill::DrawBarHead(const Theme& t, const D2D1_RECT_F& bar) {
    float x = bar.left + kBarPad, y = bar.top + 13, right = bar.right - kBarPad;
    bool slim = Width(bar) < 420;
    if(model.contextualIsland) {
        float hx=right-208;
        float tw=(std::max)(56.f,(hx-x-10)/2);
        tw=(std::min)(tw,124.f);
        if(BarButton(t,"dk.context.widgets",Rect(x,y,tw,kChipH),L"Widgets",tray==1||tray==3)){trayRequest=spec.split?3:1;if(trayRequest==tray)trayRequest=-1;ui.Wake();Poke();}
        if(BarButton(t,"dk.context.style",Rect(x+tw+4,y,tw,kChipH),L"Style",tray==2)){trayRequest=tray==2?-1:2;ui.Wake();Poke();}
        int go=history::Buttons(ui,t,"dk.hist",hx,y+kChipH/2,hist,true);
        if(go<0)SpecLoad(hist.Undo());else if(go>0)SpecLoad(hist.Redo());
        if(BarButton(t,"dk.cancel",Rect(right-136,y,66,kChipH),L"Cancel",false))finishRequest=0;
        if(BarButton(t,"dk.done",Rect(right-64,y,64,kChipH),L"Done",true))finishRequest=1;
        return;
    }
    float slot = (right - x - history::kW - 28) / 4;
    auto tool = [&](int value, const char* id, const wchar_t* name, float extra) {
        if (BarButton(t, id, Rect(x, y, slot + extra, kChipH), name, tray == value)) {
            tray = tray == value ? 0 : value;
            ui.Wake();
        }
        x += slot + extra + 6;
    };
    tool(1, "dk.widgets", slim ? L"Add" : L"+ Widget", slim ? 0.f : 12.f);
    tool(2, "dk.layout", L"Layout", 0);
    int go = history::Buttons(ui, t, "dk.hist", x, y + kChipH / 2, hist, true);
    if (go < 0) SpecLoad(hist.Undo());
    else if (go > 0) SpecLoad(hist.Redo());
    x += history::kW + 10;
    if (BarButton(t, "dk.cancel", Rect(x, y, slot, kChipH), L"Cancel", false)) Finish(false);
    x += slot + 6;
    if (BarButton(t, "dk.done", Rect(x, y, right - x, kChipH), L"Done", true)) Finish();
}

bool DeskPill::MoveWidgetSelection(WPARAM key){
    if(!model.contextualIsland||!spec.split||tray!=3)return false;
    int kind=-1;
    for(int k:spec.items)if(ui.Focused()==Ui::Id("dk.chip",k)){kind=k;break;}
    if(kind<0||!MoveItemKey(spec.items,kind,key))return false;
    previewIdle=true;Preview();return true;
}

void DeskPill::EditKey(WPARAM key) {
    bool ctrl = GetKeyState(VK_CONTROL) < 0, shift = GetKeyState(VK_SHIFT) < 0, alt=GetKeyState(VK_MENU)<0;
    if (alt && key>=VK_LEFT && key<=VK_DOWN && model.contextualIsland && spec.split && tray==3){
        MoveWidgetSelection(key);
        Poke();return;
    }
    // Browse the entire catalog with the keyboard without growing the editor.
    // A focused rail uses row steps; tabbing past a visible boundary reveals
    // the next widget before it becomes a hit target.
    if((tray==3 || (tray==1&&!model.contextualIsland)) && !ctrl && !alt){
        const auto offered=Offered();
        const int cols=Width(BarRect())>=600?4:Columns(Width(BarRect()));
        const int count=static_cast<int>(offered.size());
        const int maxRow=(std::max)(0,(count+cols-1)/cols-3);
        const uint32_t rail=Ui::Id("dk.catalog.scroll")^0x7b8b1d31u;
        if(maxRow>0 && ui.Focused()==rail && key>=VK_LEFT && key<=VK_DOWN){
            widgetRow=std::clamp(widgetRow+(key==VK_UP||key==VK_LEFT?-1:1),0,maxRow);
            ui.NoteScroll(rail);Poke();return;
        }
        if(key==VK_TAB && count>0){
            const int first=widgetRow*cols,last=(std::min)(count,first+3*cols)-1;
            if(!shift && last>=0 && last+1<count && ui.Focused()==Ui::Id("dk.chip",offered[last])){
                widgetRow=(std::min)(maxRow,widgetRow+1);
                ui.NoteScroll(rail);ui.FocusOn(Ui::Id("dk.chip",offered[last+1]));Poke();return;
            }
            if(shift && first>0 && first<count && ui.Focused()==Ui::Id("dk.chip",offered[first])){
                --widgetRow;
                ui.NoteScroll(rail);ui.FocusOn(Ui::Id("dk.chip",offered[first-1]));Poke();return;
            }
        }
    }
    if (key == VK_ESCAPE) Finish(false);
    else if (key == VK_TAB) ui.Tab(shift ? -1 : 1);
    else if (key == VK_RETURN && ctrl) Finish();
    else if (key == VK_RETURN || key == VK_SPACE) ui.FireFocus();
    else if (key == 'Z' && ctrl && hist.CanUndo()) SpecLoad(hist.Undo());
    else if (key == 'Y' && ctrl && hist.CanRedo()) SpecLoad(hist.Redo());
    else if (key >= VK_LEFT && key <= VK_DOWN && canvas) {
        float delta = key == VK_LEFT || key == VK_DOWN ? -1.f : 1.f;
        auto& shape = Sh();
        if (ctrl) shape.curve = std::clamp(shape.curve + delta * 5, 10.f, 100.f);
        else if (shift) EditPosition() = std::clamp(EditPosition() + delta * 5, 0.f, 1000.f);
        else if (key == VK_UP || key == VK_DOWN) shape.thick = std::clamp(shape.thick + delta, kThickMin, kThickMax);
        else {shape.len = (std::min)(shape.len + delta * 4, (spec.edge ? MH : MW) - kEdgeSpare);if(model.contextualIsland&&Ctx())spec.appAuto=false;}
        if(model.contextualIsland){shape.len=std::clamp(shape.len,360.f,800.f);shape.thick=std::clamp(shape.thick,30.f,48.f);shape.curve=std::clamp(shape.curve,40.f,100.f);}
        Grow(spec.items, kLenMin);
        Preview();
    }
    Poke();
}

void DeskPill::PressPill() {
    D2D1_POINT_2F m = ToLocal(pose, input.pressPos);
    float half = pose.len / 2, th = pose.thick;
    moved = false;
    bareDown = false;
    if (std::fabs(m.x - CurveX(half)) < 10 && std::fabs(m.y - th - kCurveOffset) < 10) {
        drag = Drag::Curve;
        grabY = Sh().curve + m.y * 2;
        return;
    }
    if (std::fabs(std::fabs(m.x) - half) < kGripLen && m.y > -6 && m.y < th + 6) { // its ends first: they sit over the outermost items
        drag = Drag::Len;
        grabLen = std::fabs(m.x) * 2 - Sh().len;
        return;
    }
    if (std::fabs(m.x) < 34 && m.y > th - 2 && m.y < th + kGripThick + 8) {
        drag = Drag::Thick;
        grabY = m.y - Sh().thick;
        return;
    }
    if (std::fabs(m.x) < half && m.y >= 0 && m.y < th) {
        for (const Placed& it : placed)
            if ((!model.contextualIsland || (spec.split&&previewIdle&&it.kind!=Model::kDClock&&it.kind!=Model::kDMusic&&it.kind!=Model::kDLyrics&&it.kind!=Model::kDCover&&it.kind!=Model::kDBars&&it.kind!=Model::kDTimer)) && m.x >= it.x && m.x <= it.x + it.w) { // on an item it's the item that moves; the pill moves from the space between
                drag = Drag::Item, dragKind = it.kind, offPill = false;
                return;
            }
        drag = Drag::Move;
        grabX = m.x, grabY = m.y;
        return;
    }
    bareDown = true; // a press on the bare desktop: its release finishes
}

void DeskPill::DragNow() {
    float lo, hi;
    Span(spec.edge, lo, hi);
    D2D1_POINT_2F mm = input.mouse, m = ToLocal(pose, mm);
    magnetMid = false;
    switch (drag) {
    case Drag::Len: {
        float raw = std::fabs(m.x) * 2 - grabLen, least = (std::max)(kLenMin, NeedLen(spec.items, Sh().thick)), most = hi - lo - kEdgeSpare;
        for (float pull : {least, (hi - lo) / 3, (hi - lo) / 2}) raw = Pull(raw, pull, kLenPull);
        if (raw < least) raw = least - (least - raw) * 0.12f; // resists: the items are in the way
        Sh().len = model.contextualIsland ? std::clamp(raw,360.f,800.f) : (std::min)(raw, most);if(model.contextualIsland&&Ctx())spec.appAuto=false;
        cursor = spec.edge ? IDC_SIZENS : IDC_SIZEWE;
        break;
    }
    case Drag::Curve:
        Sh().curve = std::clamp(grabY - m.y * 2, model.contextualIsland?40.f:10.f, 100.f);
        cursor = IDC_SIZENS;
        break;
    case Drag::Thick: {
        float raw = m.y - grabY;
        for (float pull : {kDefThick, 34.0f, 40.0f}) raw = Pull(raw, pull, kThickPull);
        Sh().thick = model.contextualIsland?std::clamp(raw,30.f,48.f):(std::clamp)(raw, kThickMin, kThickMax); // the tab picked only: each place keeps its own
        cursor = spec.edge ? IDC_SIZEWE : IDC_SIZENS;
        break;
    }
    case Drag::Move: {
        float dTop = mm.y, dLeft = mm.x, dRight = MW - mm.x, here = spec.edge == 0 ? dTop : spec.edge == 1 ? dLeft : dRight; // the nearest edge, once it's clearly nearer
        int best = spec.edge;
        float bestD = here - kOtherEdge;
        if (dTop < bestD) best = 0, bestD = dTop;
        if (dLeft < bestD) best = 1, bestD = dLeft;
        if (dRight < bestD) best = 2, bestD = dRight;
        if(model.contextualIsland && best==model.haloEdge) best=spec.edge;
        if (best != spec.edge) {
            spec.edge = best;
            Span(best, lo, hi);
            grabX = 0; // turning over: the cursor holds its middle
            grabY = (std::min)(grabY, Sh().thick);
            here = best == 0 ? dTop : best == 1 ? dLeft : dRight;
        }
        float along = best == 0 ? mm.x - grabX : best == 1 ? mm.y + grabX : mm.y - grabX, mid = (lo + hi) / 2;
        float room = std::min(std::max(0.f,hi-lo)/2,std::max(0.f,std::min(Sh().len,hi-lo-kEdgeSpare)/2+kEdgeSpare/2));
        along = (std::clamp)(along, lo + room, std::max(lo+room,hi-room));
        if (std::fabs(along - mid) < kMidPull) along = mid, magnetMid = true;
        EditPosition() = hi>lo?(along-lo)/(hi-lo)*1000:500.f;
        float depth = here - grabY;
        bool floating = model.contextualIsland ? cove::IslandFloats(Sh().floats, depth) : depth >= kStickAt;
        Sh().floats = floating;
        if (floating) Sh().gap = (std::clamp)(depth, kGapMin, model.contextualIsland?40.f:kGapMax);
        cursor = IDC_SIZEALL;
        break;
    }
    case Drag::Item: {
        float dx = mm.x - input.pressPos.x, dy = mm.y - input.pressPos.y;
        if (!moved && dx * dx + dy * dy < kDragStart * kDragStart) break; // not pulled yet
        moved = true;
        cursor = IDC_HAND;
        bool over = std::fabs(m.x) < pose.len / 2 + kPullOff && m.y > -kPullOff && m.y < pose.thick + kPullOff;
        auto it = std::find(spec.items.begin(), spec.items.end(), dragKind);
        if (!midSnapped) midAtPick = spec.mid, holderAtPick = Anchor(spec.items), midSnapped = true; // judged against the start: passing over the middle on the way to a side changes nothing
        midZone = false;
        if (!over) {
            if (it != spec.items.end()) spec.items.erase(it);
            spec.mid = midAtPick == dragKind ? Model::kMidAuto : midAtPick; // taken off: whatever comes back later doesn't jump to the middle
            offPill = true;
            break;
        }
        midZone = dragKind != Model::kDLyrics && std::fabs(m.x) < kMidZone; // the lyrics only borrow the middle, never hold it
        if (midZone) spec.mid = dragKind; // let go here and it holds the middle
        else spec.mid = dragKind == holderAtPick ? Model::kMidNone : midAtPick; // the holder pulled off it: nothing holds it, the row centres; anything else: as it was
        size_t at = 0;
        for (const Placed& p : placed)
            if (p.kind != dragKind && m.x > p.x + p.w / 2) ++at; // past this one's middle: it goes after it
        std::vector<int> next = spec.items;
        auto was = std::find(next.begin(), next.end(), dragKind);
        if (was != next.end()) next.erase(was);
        size_t to = 0;
        for (size_t seen = 0; to < next.size() && seen < at; ++to)
            if (next[to] != Model::kDLyrics) ++seen; // the lyrics take no place on the pill: counted past
        next.insert(next.begin() + to, dragKind);
        if(model.contextualIsland&&spec.split){
            // Order relative to a concrete neighbour in the chosen lane, rather than
            // inserting every dragged widget directly beside the center clock.
            next.erase(std::remove(next.begin(),next.end(),dragKind),next.end());
            auto fixed=[](int k){return k==Model::kDClock||k==Model::kDMusic||k==Model::kDLyrics||k==Model::kDCover||k==Model::kDBars||k==Model::kDTimer;};
            auto clock=std::find(next.begin(),next.end(),Model::kDClock);
            if(clock==next.end())clock=std::find(next.begin(),next.end(),Model::kDLayoutPivot);
            if(clock==next.end()){
                // An invisible saved pivot supports clockless app layouts without changing
                // their widget selection. Seed it from the existing left/right placement.
                auto right=std::find_if(next.begin(),next.end(),[](int k){return k!=Model::kDDate&&k!=Model::kWWeather;});
                clock=next.insert(right,Model::kDLayoutPivot);
            }
            const bool left=m.x<0;
            auto pos=left?clock:next.end();
            for(const auto& slot:placed){
                if(slot.kind==dragKind||fixed(slot.kind))continue;
                auto n=std::find(next.begin(),next.end(),slot.kind);
                if(n==next.end()||((n<clock)!=left)||m.x>slot.x+slot.w/2)continue;
                pos=n;break;
            }
            next.insert(pos,dragKind);
        }
        float need = NeedAll(next);
        if (model.contextualIsland?next.size()<=20+(std::find(next.begin(),next.end(),Model::kDLayoutPivot)!=next.end()?1u:0u):need<=hi-lo-kEdgeSpare) {
            Grow(next);
            spec.items = std::move(next);
            offPill = false;
        } else {
            if (!offPill) shake = 1; // no room: it stays in the hand
            offPill = true;
            spec.mid = midAtPick;
            midZone = false;
        }
        break;
    }
    default:
        break;
    }
}

void DeskPill::Land() {
    bool bare = bareDown;
    bareDown = false;
    Drag kind = drag;
    drag = Drag::None;
    dragKind = -1;
    magnetMid = midZone = midSnapped = false;
    moved = false;
    if (bare) { // a click away
        Finish(false);
        return;
    }
    if (kind == Drag::None) return;
    if (kind == Drag::Thick || kind == Drag::Len) Grow(spec.items, kLenMin);
    Preview();
    if (FillNow() == kFillClear) inkDue = lastFrame + 0.15; // settled somewhere new
    Poke();
}

void DeskPill::DrawFloater(const Theme& t) { // the item in the hand
    if (drag != Drag::Item || dragKind < 0 || !moved) return;
    Canvas& c = *canvas;
    std::wstring text;
    int icon = 0;
    bool idle = false;
    Text(dragKind, text, icon, idle);
    if (idle) text = Model::DeskItemName(dragKind);
    float w = (icon ? 20.0f : 0) + (text.empty() ? 0 : c.Measure(text, Weight::Medium, 12)) + 26, h = 30;
    D2D1_RECT_F r = Rect(input.mouse.x - w / 2, input.mouse.y - h / 2, w, h);
    c.Fill(Rect(r.left, r.top + 3, w, h), h / 2, Color{0, 0, 0, 0.28f});
    c.Fill(r, h / 2, offPill ? t.track.Mix(t.cardHi, 0.3f) : t.accent);
    Color ink = offPill ? t.text : t.onAccent;
    float x = r.left + 13;
    if (icon) c.Icon(icon, {x + 8, input.mouse.y}, 15, ink, true), x += 20;
    if (!text.empty()) c.Text(text, Rect(x, r.top, r.right - x, h), Weight::Medium, 12, ink);
}
