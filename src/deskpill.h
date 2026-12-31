#pragma once
#include "lyric_handoff.h"
#include "media_art_gap.h"
#include <windows.h>
#include <d3d11.h>
#include <dcomp.h>
#include <dxgi1_3.h>

#include <array>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "anim.h"
#include "access.h"
#include "history.h"
#include "model.h"
#include "theme.h"
#include "ui.h"

// The long pill on the desktop: its own small window, on any edge, stuck to it or floating clear of it. While it's being
// arranged the window takes the whole screen and shows the wallpaper, so the pill is set where it will really sit.
// The normal island and the panel know nothing of its edge or its float. With nothing to animate it draws nothing.
class DeskPill {
public:
    explicit DeskPill(Model& model);
    ~DeskPill();
    DeskPill(const DeskPill&) = delete;
    DeskPill& operator=(const DeskPill&) = delete;

    bool Create();
    void Want(bool up, HMONITOR on, bool immediate = false); // the drawer's verdict: the desktop is what's under it, or not
    bool Up() const { return wantUp; } // it's there or on its way: the island steps aside
    bool Holds() const { return ctx != nullptr; } // it has something on the shared device
    void Edit(HMONITOR on, int from = Model::kEditFromLong); // from: which pill was right clicked, for the tab it opens on
    void Studio(HMONITOR on); // the same stage, the wallpaper filling the screen, for arranging the widgets
    bool Editing() const { return editing || leaving; }
    bool WidgetStudio() const {return studio && Editing() && model.studioKind==Model::kStudioWidgets;}
    bool EditorOwnsScreen() const { return Editing()&&!entryPending&&!studioOpening; }
    bool MouseOn() const; // the cursor is inside the visible region
    bool MouseOnAt(POINT point) const; // point on the actual native region
    bool MouseApproaching() const; // floating island's edge-to-body corridor, never a hit target
    bool MouseApproachingAt(POINT point,bool cursorKnown=true) const;
    RECT Spot(HMONITOR on); // where it sits, in screen pixels
    void Second(); // what it shows may have changed
    void MediaChanged() { if(wantUp&&!Editing())Watch(); }
    void Raise() { if (hwnd) SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE); } // over what just went fullscreen
    bool ShelfCueEligible() const {return hwnd&&wantUp&&!Editing()&&!aside&&!compactDropHover&&!compactDropAt&&IsWindowVisible(hwnd);}
    void SetShelfCaptureCue(ULONGLONG at) {
        if(shelfCaptureCueAt==at)return;
        shelfCaptureCueAt=at;
        if(wantUp&&!Editing()&&!aside)dirty=true; // no relay, reflow or native region change
    }
    void Refresh() { if (wantUp || Editing()) Poke(); } // the theme moved: it paints only when told
    void OnDisplayChange(HMONITOR on = nullptr);
    void Measure(HMONITOR on); // the screen's size in dips
    HMONITOR Screen() const { return screen; }
    struct SharedDev {
        uint32_t gen = 0;
        ComPtr<ID3D11Device> d3d;
        ComPtr<IDXGIFactory2> factory;
        ComPtr<ID2D1Device> d2d;
        ComPtr<IDCompositionDesktopDevice> dcomp;
        ComPtr<ID2D1Bitmap1> cover;
        ComPtr<ID2D1Bitmap> coverBlur;
        uint64_t coverId = ~0ull,coverRecording=0;
        std::wstring coverSource,coverTitle,outgoingTitle;
        bool coverMusic=false,outgoingMusic=false;
        uint64_t coverFadeAt=0,acceptedCoverId=0,acceptedCoverRecording=0;
        cove::MediaArtGap coverGap;
        ComPtr<ID2D1Bitmap1> outgoingCover;
        void Reset() {
            cover.Reset();
            coverBlur.Reset();
            coverId = ~0ull;coverRecording=0;coverSource.clear();coverTitle.clear();outgoingTitle.clear();coverMusic=outgoingMusic=false;coverFadeAt=acceptedCoverId=acceptedCoverRecording=0;coverGap={};outgoingCover.Reset();
            dcomp.Reset();
            d2d.Reset();
            factory.Reset();
            if (d3d) gfx::Settle(d3d.Get());
            d3d.Reset();
        }
        bool Ok() const { return d3d && factory && d2d && dcomp; }
    };
    std::shared_ptr<SharedDev> Shared() const { return dev; }
    void SetShared(std::shared_ptr<SharedDev> s) { dev = std::move(s); }
    void SetOverApp(bool v) { // it wears its own body over an app
        if (v == onApp) return;
        onApp = v;
        if(model.contextualIsland&&leaving&&!studio){
            previewApps=onApp;SyncItems();relay=true;
        }else if(!Editing()&&model.contextualIsland) {SyncItems();relay=true;}
        if (FillNow() == kFillClear) inkDue = lastFrame + 0.05;
        if (!wantUp) return;
        if (!Editing()) shapeShift = true, FitWindow(); // room for both while it changes over
        Poke();
    }
    void LookBehind() { if (wantUp && !Editing()) SampleInk(); } // windows moved, or the wallpaper changed: clear's ink looks again now

    bool Needs() const { return dirty; }
    HANDLE Wait() const { return revealAfterFrame||entrySubmitted ? nullptr : frameWait; }
    bool Ready() const { return revealAfterFrame || entrySubmitted || !frameWait || !dev || devGen != dev->gen || WaitForSingleObject(frameWait, 0) == WAIT_OBJECT_0; } // its own screen can take a frame: asked only right before Frame, the signal is spent here. a lost device's may never come
    void Frame(const Theme& shell);

    std::function<void()> onEditReady; // valid editor frame committed, then relinquish drawer ownership
    std::function<void()> onOpen, onEdit, onDone; // a click, a right click, the editor gone
    std::function<void()> onLook, onStudioDone; // the editor wants another theme showing; the widgets editor gone
    std::function<void()> onTidy; // it's gone, or has rested a while: a good time to hand memory back, if nothing else is moving
    std::function<void()> onDrag; // something dragged onto it: the panel's shelf takes it
    std::function<void()> onDragLeave; // full-shelf handoff may be cancelled before reaching the drawer
    std::function<void(bool held)> onDodge; // asked out of the way: alt held over it, or a middle click or sideways flick
    void Aside(bool on, bool hoverReturn = false); // an empty region: nothing of it shows and every click lands on what's under it
    HWND Window() const { return hwnd; }
    bool CompactDropReady() const { return model.contextualIsland && model.compactDrop && wantUp && !Editing() && !aside; }
    void CompactDropHover(bool active);
    void CompactDropPosition(POINTL pt);
    bool CompactDropDone(IDataObject* data,const sys::Shelf::DragContext& context);

private:
    struct Spec { // what's kept; a working copy while editing, published only on Done
        struct Shape { // what it can be on its own in each place
            float len = 560, gap = 10;
            bool floats = true;
            float thick = 30, curve = 100; // and with it, how big its type is
        } shape[2]; // on the desktop, not on the desktop
        int edge = 0;
        float pos = 500, appPos = 500;
        bool appAuto = true;
        bool deskPinned=true, appPinned=false; // editor draft visibility, committed with shape
        bool desk = true; // the long pill on the desktop; false: the regular one there
        bool apps = false; // the long pill when not on desktop; false: the regular one there
        int fill = 0, fillApps = 0; // its body on the desktop, and over an app
        std::vector<int> items; // the set showing now
        std::vector<int> itemsOther; // the other context's set, while split
        bool split = false; // its own widgets when not on desktop
        bool hideNext = false; // the next event without its title
        int mid = Model::kMidAuto, midOther = Model::kMidAuto; // what holds the middle, for items and for itemsOther
    };
    int itemsCtx = 0; // which context spec.items holds now: 0 the desktop's, 1 over apps
    void SyncItems(); // the set for the context showing: swapped in as it changes
    const std::vector<int>& DeskSet() const { return itemsCtx == 0 ? spec.items : spec.itemsOther; }
    const std::vector<int>& AppsSet() const { return itemsCtx == 0 ? spec.itemsOther : spec.items; }
    int DeskMid() const { return itemsCtx == 0 ? spec.mid : spec.midOther; }
    int AppsMid() const { return itemsCtx == 0 ? spec.midOther : spec.mid; }
    int Anchor(const std::vector<int>& items) const; // the item holding the middle, or -1: one centred row
    struct Pose { // where it's drawn: its edge side's middle, turned to its edge
        float ax = 0, ay = 0, angle = 0, len = 0, thick = 0, flat = 0, curve = 100;
    };
    struct Placed { // an item laid out along the pill
        int kind;
        float x, w;
        std::wstring text;
        int icon;
        bool idle; // nothing to show right now: only the editor draws it, faint, so it can be moved
    };
    enum class Drag { None, Move, Len, Thick, Curve, Item };
    enum Fill { kFillTheme, kFillAccent, kFillGlass, kFillClear, kFillGradient };

    static LRESULT CALLBACK Proc(HWND, UINT, WPARAM, LPARAM);
    LRESULT Handle(UINT msg, WPARAM wp, LPARAM lp);
    bool HitNative(int x,int y) const;
    void Poke() { dirty = relay = true; }
    std::wstring Shown() const; // what it shows, as one string to compare
    void Watch(); // what it shows against what it showed: a frame only when that changed; the next lyric line is waited for to the moment
    int Ctx() const { return ((editing || leaving ? previewApps : spec.apps && onApp) ? 1 : 0); }
    float& EditPosition(){return model.contextualIsland&&Ctx()?spec.appPos:spec.pos;}
    bool previewIdle=false; // which of its two it is now; the editor shows the tab that's picked
    Spec::Shape& Sh() { return spec.shape[Ctx()]; }
    const Spec::Shape& Sh() const { return spec.shape[Ctx()]; }
    int FillNow() const { return Ctx() ? spec.fillApps : spec.fill; }

    void DropAppItems();
    void Span(int edge, float& lo, float& hi) const; // the stretch of that edge it may sit on
    Pose Goal(int ctx,float forcedWidth=0) const; // where the spec puts that one
    Pose Goal() const { return Goal(Ctx()); }
    D2D1_RECT_F Reach(float pad) const; // the room both of its shapes take together
    bool StepRest(float dt); // resting: eases over to the other shape as the place changes
    void Grow(const std::vector<int>& items, float least = 0); // items are shared: both have to fit them, each at its own thickness
    float NeedAll(const std::vector<int>& items); // the most either shape in use needs for these
    void SetPreview(bool apps); // the editor's tab: which of the two it shows and changes
    void FitSong(std::vector<Placed>& all, size_t from, size_t to, float room, float gap, float thick); // a long title gives way, nothing else does
    D2D1_MATRIX_3X2_F Local(const Pose& p) const;
    D2D1_POINT_2F ToLocal(const Pose& p, D2D1_POINT_2F screen) const;
    D2D1_RECT_F Box(const Pose& p, float pad) const; // its bounds on the screen, in dips
    void FitWindow(); // stable bounded lyric envelope; editing: the whole screen
    D2D1_RECT_F BufferBounds() const;
    std::wstring CurrentLyric() const;
    std::wstring frameLyric, previousFrameLyric;
    bool samplingLyric=false;

    bool EnsureDev();
    bool MakeDevice(); // the shared d3d and d2d, and composition if there's none yet
    bool MakeSwap(); // this window's context, swapchain and buffers on that device
    bool RenewDev(); // a fresh device under the same composition: the editor's full-screen pools go back with the old one
    void FreeDev();
    bool SizeBuffers(UINT w, UINT h);

    void LoadWall(bool sharp); // the wallpaper for this screen, for the editor and for glass
    D2D1_RECT_F WallRect() const; // where it lands, as windows places it
    void SampleInk(); // clear: black or white, from what's on screen right beside it

    std::vector<Placed> LayOut(const std::vector<int>& items, float len, float thick, float dt=0);
    float NeedLen(const std::vector<int>& items, float thick); // the shortest it can be with these items
    void Text(int kind, std::wstring& text, int& icon, bool& idle) const;
    float ItemW(int kind, const std::wstring& text, int icon, bool idle, float thick); // along the pill
    bool Has(int kind) const;
    std::vector<int> ContentItems() const;
    uint64_t coverWaitAt=0;
    const std::wstring& PresentedRawSong(bool* music=nullptr) const;
    std::wstring PresentedSong() const;
    void SyncCover(); // the song's art, only while the cover item is on it
    bool StepBars(float dt, double now); // true while they move
    ComPtr<ID2D1Geometry> BuildBody(float len, float thick, float flat, float curve) const;
    void DrawPill(const Theme& t, const Pose& p, float alpha, float dt=0);

    // the editor, in deskpill_edit.cpp
    bool StepEdit(float dt);
    void DrawBackdrop();
    void DrawGuides(const Theme& t);
    void DrawGrips(const Theme& t);
    void DrawBar(const Theme& t);
    void PressPill();
    void DragNow();
    void Land(); // the drag ended: clamp, save
    void Commit(); // the working copy into the model and the registry
    void Finish(bool save = true);
    void Leave(); // faded out: back to a plain pill
    bool Seg(const Theme& t, const char* key, const D2D1_RECT_F& r, const wchar_t* const* names, int n, int& value);
    D2D1_RECT_F BarRect() const;
    std::vector<int> Offered() const;
    void DrawFloater(const Theme& t);
    int tray = 0, widgetRow = 0;
    int trayRequest=-1,scopeRequest=-1;
    float sectionAlpha=1.f; // one stable panel; only its body transitions
    static constexpr int kKeys = 0x52B2;
    void Preview();
    void EditKey(WPARAM key);
    bool MoveWidgetSelection(WPARAM key);
    void DrawBarHead(const Theme& t, const D2D1_RECT_F& bar); // the panel's top row: place, form, own widgets, undo, reset, done
    bool BarButton(const Theme& t, const char* key, const D2D1_RECT_F& r, const wchar_t* label, bool primary);
    void DrawStudio(const Theme& t);

    static constexpr int kEscKey = 0x52B1; // while editing: the pill never takes the keyboard, a hotkey reaches it anyway

    friend struct IslandChecks;
    Model& model;
    Spec spec;
    Spec exitSpec; // immutable visual-only draft until controls finish fading
    int exitItemsCtx=0;
    bool exitPreviewApps=false,exitPreviewIdle=false;
    int finishRequest=-1; // deferred contextual Done/Cancel after presenting the last editor frame
    History hist; // the editor's undo: the whole spec
    int editRun = 0; // bumps as the editor opens: its undo starts afresh
    History::Snap SpecSnap() const;
    void SpecLoad(const History::Snap& s);
    HWND hwnd = nullptr;
    IDropTarget* handOff = nullptr; // passes a drag on to the panel
    HMONITOR screen = nullptr;
    std::wstring placementId, editPlacementId; // stable identity, frozen while editing
    int placementEnabledNow=-1;
    uint64_t placementVersionNow=0;
    RECT monitor = {}, work = {};
    float scale = 1, MW = 0, MH = 0;
    D2D1_POINT_2F view{}, windowView{}; // buffer and native window origins in monitor dips
    UINT fitW=1,fitH=1; // bounded requested render surface (not HWND size)
    bool entryPixelCheck=false;int entryPixelAlpha=-1; // native fixture only: read a pixel before critical Present
    bool entryPending=false,entrySubmitted=false; // first frame remains the live island until its presenter commits
    static constexpr UINT kEntryCommitMsg=WM_APP+0x76;
    bool studioOpening=false,studioDoneAfterPresent=false;
    bool doneAfterPresent=false; // let the drawer arbitrate ownership only after the compact frame
    bool onApp = false, previewApps = false;
    bool wantUp = false, editing = false, leaving = false, dirty = false, hot = false, tracking = false;
    bool aside = false; // stepped aside for the dodge
    float flick = 0; // a sideways swipe, gathered until it's a real one
    ULONGLONG flickAt = 0;
    static constexpr UINT_PTR kPeekDelay = 3, kPeekClose = 4;
    enum class Quick { None, Timer, Record, Focus, Watch, Files, Music, Sound, Clock, Count };
    struct Activities {
        Quick list[static_cast<int>(Quick::Count) - 1]{};
        int count = 0, active = 0;
        Quick Current() const { return list[active]; }
    };
    Activities Available() const;
    void ShowQuick(bool show);
    void ClearQuick();
    void OpenClick();
    void OpenPrimary();
    bool StepQuick(float dt);
    Pose QuickPose(Pose p, float fade) const;
    void DrawQuick(const Theme& t, const Pose& p, float a);
    int QuickHit(D2D1_POINT_2F pt) const;
    void QuickAction(int hit);
    void ShapeRegion(const Pose& p);
    POINT lastRegion[68]{};
    std::array<float,10> lastRegionPose{}; // exact compact geometry; sentinel still invalidates editor/hide changes
    bool lastRegionPoseValid=false;
    struct HostGlass;
    HostGlass* hostGlass = nullptr;
    bool hostGlassWanted = false, hostGlassRejected = false; // failed WUC surface interop falls back once
    bool compactDropHover=false, compactDropAccepted=false, rightPressed=false;
    ULONGLONG compactDropAt=0,shelfCaptureCueAt=0;
    float dropGlow=0,dropLocal=0,dropLocalGoal=0;
    bool CreateHostGlass();
    bool HostBackdrop(bool want);
    bool HostBackdropReady() const;
    bool HostSwapPresented();
    bool EntryCommitReady();
    bool swapPending=false; // keep last completed visual until replacement presents
    float glassBlend=0.f; // opaque until the real clipped backdrop is ready
    bool SizeReplacement(UINT w,UINT h);
    void HostGlassMask(ID2D1Geometry* shape, const D2D1_MATRIX_3X2_F& matrix);
    void ReleaseHostGlass();
    anim::Spring peek;
    bool peekRoom = false;
    Quick selected = Quick::None, pressedActivity = Quick::None;
    int quickDown = 0;
    anim::Spring appear; // 0 away .. 100 in place
    Pose pose; // what's drawn; follows Goal while editing
    Pose rest; // what's drawn at rest
    bool shapeShift = false; // going from one shape to the other: the window has room for both
    bool studio = false; // the stage holds the widgets, not the pill
    float intro = 0; // the editor's backdrop, 0 the real desktop .. 1 the wallpaper
    float inkDark = 0, inkGoal = 0; // clear's ink, eased
    int inkTick = 0; // seconds toward clear's next look, each pill its own: shared, every other one never got its turn
    double inkDue = 0; // a look at what's behind, once it has settled
    bool inkAfterIntro = false; // and once the editor's backdrop is up
    double lastFrame = 0;
    std::wstring sig; // what a resting pill last showed

    Input input;
    Ui ui;
    Access access; // the same native UI Automation provider as the panel
    LPCWSTR cursor = IDC_HAND;
    std::vector<Placed> placed; // this frame's items, for hit tests
    std::vector<Placed> laid; // the layout itself: kept while only the bars move, its x where each item belongs
    bool relay = true; // laid is out of date
    float laidLen = -1, laidThick = -1; // what it was made for
    std::wstring laidSong;
    Pose drawnPose{}; // where this frame drew it: a click is told which item it landed on
    bool drawnOnce = false;
    bool revealAfterFrame = false; // suppress stale content when editor changes its window origin
    int midAt = -1; // which of them holds the middle, where a sung line goes
    Placed midLast{}, midWas{}; // the middle as last drawn; what it was as a fade began, going out
    bool midLastOn = false, midHad = false, midFading = false;
    cove::LyricHandoff midHandoff;
    std::wstring midRecording;
    uint64_t midRecordingId=0;
    int midContext=-1;
    // Native verification: count the actual positive-opacity media draws.
    int midVisibleDraws=0;
    float midVisibleAlpha=0;
    std::wstring midVisibleText;
    std::wstring midKey; // a sung line by its words, anything else by its kind: the clock ticking isn't a change
    double midSince = 0;
    float mediaLaneWidth=-1;
    int mediaLaneContext=-1;
    bool mediaLaneMoving=false;

    Drag drag = Drag::None;
    bool pressedOnBar = false, moved = false, offPill = false, bareDown = false;
    float grabX = 0, grabY = 0, grabLen = 0;
    int dragKind = -1;
    float shake = 0; // an item that won't fit: the pill says no
    bool magnetMid = false; // the drag is held at the edge's middle
    bool midZone = false; // an item held over the pill's middle: let go and it holds it
    bool midSnapped = false; // the middle as it was when this drag began, taken once
    int midAtPick = Model::kMidAuto, holderAtPick = -1; // the saved choice, and the item that held the middle then
    int wallFor = 0; // 0 none, 1 glass only, 2 sharp too
    bool devWide = false; // the device drew the whole screen (the editor): a fresh one hands the driver's pools back
    bool trimArmed = false, trimDue = false; // resting: a tidy-up is on its way, or due on the next frame

    std::shared_ptr<SharedDev> dev;
    uint32_t devGen = 0;
    ComPtr<ID2D1DeviceContext> ctx;
    ComPtr<IDXGISwapChain2> swap;
    ComPtr<ID2D1Bitmap1> buf, wall;
    ComPtr<ID2D1Bitmap> wallBlur;
    ComPtr<IWICBitmap> wallSmall; // the wallpaper for glass, small, in plain memory: it outlives the device, so coming back reads no file
    std::wstring wallKey; // the file and its write time wallSmall was made from
    D2D1_SIZE_F wallSize{}; // in pixels
    Color wallColor{0.1f, 0.1f, 0.12f, 1}; // no picture: windows' plain color
    DWORD wallPos = 0;
    ComPtr<IDCompositionTarget> target;
    ComPtr<IDCompositionVisual2> visual;
    HANDLE frameWait = nullptr;
    UINT bufW = 0, bufH = 0;
    std::unique_ptr<Canvas> canvas;
    ComPtr<ID2D1Geometry> body;
    float bars[4] = {}; // the small visualizer's levels, eased
    float bodyLen = -1, bodyThick = -1, bodyFlat = -1, bodyCurve = -1;
};
