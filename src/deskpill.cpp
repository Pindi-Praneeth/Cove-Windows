#include "report.h"
#include "text_entry_keys.h"
// The desktop pill at rest: its window, its device, its body and what it shows.
#include "deskpill.h"
#include "interaction_motion.h"
#include "appearance_policy.h"
#include "verification.h"
#include "cove_logic.h"
#include "island_media_fit.h"

#include <d2d1_1helper.h>
#include <dwmapi.h>
#include <shellscalingapi.h>
#include <shobjidl.h>
#include <windowsx.h>

#include <algorithm>
#include <cmath>
#include <ctime>

#include "glyphs.h"
#include "shelf_capture_fx.h"
#include "pages.h"
#include "sys.h"
#include "weather_credit.h"

namespace {

constexpr wchar_t kClass[] = L"CoveDeskPill";
constexpr float kPad = 18; // room around it in its window: the bounce, the shoulders
constexpr float kEdgeRoom = 12; // never closer than this to the end of its edge
constexpr float kFillet = 10; // the shoulders where a stuck pill meets the edge
constexpr float kItemGap = 12;
const Color kRecRed = Color::Rgb(0xFF4D4D); // the recording dot
constexpr float kRecDot = 4.5f; // its radius, before the type scale
constexpr float kSongLeast = 80; // a song's title is never squeezed below this, and never asks for more of the pill's own length
constexpr float kShapeRate = 12, kShapeFlat = 8; // changing over between its two shapes
constexpr float kBlurSigma = 22, kBlurSigmaPx = 1024; // on a picture this many pixels across: smaller ones blur less for the same look
constexpr float kInkToBlack = 0.52f, kInkToWhite = 0.42f; // apart, so a mid gray wallpaper doesn't flip it back and forth
constexpr float kTextBox = 16; // text box height at the base size
// Native editor fixture only: read the actual composed alpha from the new
// GPU backbuffer before its first Present. Never runs in production.
int EntryPixelAlpha(ID3D11Device* device,IDXGISwapChain2* chain,UINT x,UINT y){
    ComPtr<ID3D11Texture2D> source,staging;
    if(!device||!chain||FAILED(chain->GetBuffer(0,IID_PPV_ARGS(&source))))return -1;
    D3D11_TEXTURE2D_DESC desc{};source->GetDesc(&desc);
    if(x>=desc.Width||y>=desc.Height||desc.Format!=DXGI_FORMAT_B8G8R8A8_UNORM)return -1;
    desc.Width=desc.Height=desc.MipLevels=desc.ArraySize=1;
    desc.BindFlags=desc.MiscFlags=0;desc.Usage=D3D11_USAGE_STAGING;desc.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
    if(FAILED(device->CreateTexture2D(&desc,nullptr,&staging)))return -1;
    ComPtr<ID3D11DeviceContext> immediate;device->GetImmediateContext(&immediate);
    const D3D11_BOX sample{x,y,0,x+1,y+1,1};
    immediate->CopySubresourceRegion(staging.Get(),0,0,0,0,source.Get(),0,&sample);
    D3D11_MAPPED_SUBRESOURCE mapped{};
    if(FAILED(immediate->Map(staging.Get(),0,D3D11_MAP_READ,0,&mapped)))return -1;
    const int alpha=static_cast<const BYTE*>(mapped.pData)[3];immediate->Unmap(staging.Get(),0);
    return alpha;
}


class DropHandOff final : public IDropTarget { // a drag over the pill: the panel drops open on the shelf, the pill steps aside, and the drag lands there
public:
    explicit DropHandOff(DeskPill* p) : pill(p) {}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** out) override {
        if (id == IID_IUnknown || id == IID_IDropTarget) {
            *out = static_cast<IDropTarget*>(this);
            AddRef();
            return S_OK;
        }
        *out = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return (ULONG)InterlockedIncrement(&refs); }
    ULONG STDMETHODCALLTYPE Release() override {
        LONG n = InterlockedDecrement(&refs);
        if (!n) delete this;
        return (ULONG)n;
    }
    HRESULT STDMETHODCALLTYPE DragEnter(IDataObject* data, DWORD, POINTL pt, DWORD* effect) override {
        if (compact && pill) pill->CompactDropHover(false);
        compact=false; handoff=false; context={};
        if (!(*effect & DROPEFFECT_COPY) || !sys::Shelf::Accepts(data)) { *effect = DROPEFFECT_NONE; return S_OK; }
        compact = pill && pill->CompactDropReady();
        if (compact) { context=sys::Shelf::ObserveDragContext(); *effect = DROPEFFECT_COPY; pill->CompactDropHover(true); pill->CompactDropPosition(pt); }
        else {
            *effect = DROPEFFECT_NONE; // default hand-off to the full Shelf
            if (pill && pill->onDrag) { handoff=true; pill->onDrag(); }
        }
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE DragOver(DWORD, POINTL pt, DWORD* effect) override {
        if(compact && pill)pill->CompactDropPosition(pt);
        *effect = compact && pill && pill->CompactDropReady() && (*effect & DROPEFFECT_COPY) ? DROPEFFECT_COPY : DROPEFFECT_NONE;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE DragLeave() override {
        if (compact && pill) pill->CompactDropHover(false);
        if (handoff && pill && pill->onDragLeave) pill->onDragLeave();
        compact=false; handoff=false; context={}; return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Drop(IDataObject* data, DWORD, POINTL, DWORD* effect) override {
        bool accepted = compact && pill && pill->CompactDropReady() && (*effect & DROPEFFECT_COPY) && pill->CompactDropDone(data,context);
        if (compact && pill) pill->CompactDropHover(false);
        if (handoff && pill && pill->onDragLeave) pill->onDragLeave();
        compact=false; handoff=false; context={};
        *effect=accepted?DROPEFFECT_COPY:DROPEFFECT_NONE;
        return S_OK;
    }
    DeskPill* pill; // cleared before the pill goes, ole may still hold a reference

private:
    LONG refs = 1;
    bool compact=false, handoff=false;
    sys::Shelf::DragContext context;
};
constexpr float kBaseThick = 34; // the thickness its type is designed at
constexpr UINT kGlassMaxPx = 512; // blurred anyway: a small decode, kept
constexpr UINT64 kTexMem = 8ull << 20, kEditTexMem = 24ull << 20; // d2d's own cache at most: a pill's type and shapes, or a whole screen of the editor's
constexpr float kArtInset = 8; // the cover: the pill's thickness less this
constexpr UINT kCoverPx = 128; // a small square: no more is ever drawn
constexpr float kBarW = 3.5f, kBarStep = 6, kBarLow = 3, kBarRise = 11; // the visualizer, as the small pill's
constexpr int kBarCount = 4;
constexpr UINT kBarsSync = 4; // vsyncs per frame while only they move: about 15 a second at 60 Hz, as the small pill's
constexpr float kBarsWake = 0.02f; // the visualizer's level that counts as sound
constexpr UINT_PTR kLyricTimer = 1, kTrimTimer = 2, kCoverWaitTimer=6;
constexpr ULONGLONG kFlickRestMs = 350; // a pause this long and a sideways swipe starts over, as the island's
constexpr UINT kTrimMs = 3000; // resting this long: what showing up and the editor left behind goes back, as the small pill's
constexpr double kLyricSoon = 1.2; // a line due sooner than the next second's look is waited for on its own
constexpr UINT kLyricLateMs = 20; // just past the line's start, so it's there when looked
constexpr double kMidFade = 0.62; // seconds: a line hands over to the next, or to what the middle holds
constexpr float kMidRise = 9; // the words drift up through the change, as a lyric sheet scrolls
constexpr float kMidOut = 0.55f, kMidIn = 0.3f; // of the fade: the old is gone by this much; the new starts at this much, so they barely cross

bool Stretchy(int kind) { return kind == Model::kDMusic || kind == Model::kDLyrics || kind == Model::kDNext; } // a long title or line gives way

bool In(const std::vector<int>& items, int kind) { return std::find(items.begin(), items.end(), kind) != items.end(); }


double Seconds() {
    static LARGE_INTEGER freq = [] { LARGE_INTEGER f; QueryPerformanceFrequency(&f); return f; }();
    LARGE_INTEGER n;
    QueryPerformanceCounter(&n);
    return (double)n.QuadPart / freq.QuadPart;
}

float TypeScale(float thick) { return (std::clamp)(thick / kBaseThick, 0.8f, 1.35f); }

bool WallInfo(const RECT& mon, std::wstring& path, DWORD& pos, Color& solid) { // this screen's picture, as windows places it
    ComPtr<IDesktopWallpaper> dw;
    if (FAILED(CoCreateInstance(__uuidof(DesktopWallpaper), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&dw)))) {
        path = theme::WallPath();
        pos = DWPOS_FILL;
        return !path.empty();
    }
    COLORREF bg = 0;
    if (SUCCEEDED(dw->GetBackgroundColor(&bg))) solid = Color{GetRValue(bg) / 255.0f, GetGValue(bg) / 255.0f, GetBValue(bg) / 255.0f, 1};
    DESKTOP_WALLPAPER_POSITION p = DWPOS_FILL;
    if (SUCCEEDED(dw->GetPosition(&p))) pos = (DWORD)p;
    UINT n = 0;
    dw->GetMonitorDevicePathCount(&n);
    for (UINT i = 0; i < n; ++i) {
        LPWSTR id = nullptr;
        if (FAILED(dw->GetMonitorDevicePathAt(i, &id)) || !id) continue;
        RECT r{};
        bool here = SUCCEEDED(dw->GetMonitorRECT(id, &r)) && EqualRect(&r, &mon);
        LPWSTR file = nullptr;
        if (here && SUCCEEDED(dw->GetWallpaper(id, &file)) && file) path = file;
        if (file) CoTaskMemFree(file);
        CoTaskMemFree(id);
        if (here) break;
    }
    if (path.empty()) path = theme::WallPath();
    return !path.empty();
}

std::wstring FileKey(const std::wstring& path) { // windows rewrites its copy of the wallpaper under the same name: the write time tells them apart
    WIN32_FILE_ATTRIBUTE_DATA info{};
    if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &info)) return path;
    return path + L"|" + std::to_wstring(info.ftLastWriteTime.dwHighDateTime) + L"|" + std::to_wstring(info.ftLastWriteTime.dwLowDateTime);
}

ComPtr<IWICBitmapSource> Within(ComPtr<IWICBitmapSource> src, UINT maxPx) { // a jpeg's scaled decode only lands near the size asked for: brought down to it, or as it is when it fits
    UINT w = 0, h = 0;
    if (!src || FAILED(src->GetSize(&w, &h)) || w == 0 || h == 0) return nullptr;
    UINT big = (std::max)(w, h);
    if (big <= maxPx) return src;
    ComPtr<IWICBitmapScaler> scaler;
    ComPtr<IWICBitmap> out; // scaled for good: the bigger one can go
    if (FAILED(gfx::Wic()->CreateBitmapScaler(&scaler)) ||
        FAILED(scaler->Initialize(src.Get(), (std::max)(w * maxPx / big, 1u), (std::max)(h * maxPx / big, 1u), WICBitmapInterpolationModeFant)) ||
        FAILED(gfx::Wic()->CreateBitmapFromSource(scaler.Get(), WICBitmapCacheOnLoad, &out)))
        return nullptr;
    return out;
}

ComPtr<IWICBitmap> SmallWall(const ComPtr<IWICBitmapSource>& wall) { // at most kGlassMaxPx, decoded for good
    ComPtr<IWICBitmapSource> src = Within(wall, kGlassMaxPx);
    ComPtr<IWICBitmap> out;
    if (!src || FAILED(gfx::Wic()->CreateBitmapFromSource(src.Get(), WICBitmapCacheOnLoad, &out))) return nullptr;
    return out;
}

}

DeskPill::DeskPill(Model& m) : model(m), dev(std::make_shared<SharedDev>()) {}

DeskPill::~DeskPill() {
    access.Detach();
    FreeDev();
    if (handOff) {
        RevokeDragDrop(hwnd);
        static_cast<DropHandOff*>(handOff)->pill = nullptr;
        handOff->Release();
    }
    if (hwnd) DestroyWindow(hwnd);
}

bool DeskPill::Create() {
    static bool registered = [] {
        WNDCLASSEXW wc = {sizeof(wc)};
        wc.style = CS_DBLCLKS;
        wc.lpfnWndProc = Proc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.lpszClassName = kClass;
        return RegisterClassExW(&wc) != 0;
    }();
    if (!registered) return false;
    CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_NOREDIRECTIONBITMAP, kClass, L"Cove desktop pill", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr,
                    GetModuleHandleW(nullptr), this); // Proc keeps the handle
    if (!hwnd) return false;
    access.Attach(hwnd,L"Cove island and widget placement");
    BOOL off = TRUE;
    DwmSetWindowAttribute(hwnd, DWMWA_TRANSITIONS_FORCEDISABLED, &off, sizeof(off));
    auto* drop = new DropHandOff(this); // it sits on the edge the panel drops from: a dragged file has to get through it
    if (SUCCEEDED(RegisterDragDrop(hwnd, drop))) handOff = drop;
    else drop->Release();
    return true;
}

LRESULT CALLBACK DeskPill::Proc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_NCCREATE) SetWindowLongPtrW(h, GWLP_USERDATA, (LONG_PTR)reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
    auto* self = reinterpret_cast<DeskPill*>(GetWindowLongPtrW(h, GWLP_USERDATA));
    if (self && !self->hwnd) self->hwnd = h;
    return self ? self->Handle(msg, wp, lp) : DefWindowProcW(h, msg, wp, lp);
}

LRESULT DeskPill::Handle(UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_GETOBJECT:{
        access.Enable(model.a11yReader!=0);
        LRESULT result=0;
        if(access.OnGetObject(wp,lp,result))return result;
        break;
    }
    case kEntryCommitMsg:
        if(entryPending&&entrySubmitted)Poke();return 0;
    case Access::kMsg:
        if(!leaving){access.Apply(ui,wp,lp);Poke();}return 0;
    case WM_TIMER:
        if(wp==kCoverWaitTimer){KillTimer(hwnd,kCoverWaitTimer);coverWaitAt=0;Refresh();return 0;}
        if (wp == 5) {
            KillTimer(hwnd, 5);
            if (!model.contextualIsland && wantUp && !Editing() && onOpen) OpenPrimary();
            return 0;
        }
        if (wp == kPeekDelay || wp == kPeekClose) {
            KillTimer(hwnd, wp);
            if (!model.contextualIsland && !Editing() && wantUp && !input.down && hot == (wp == kPeekDelay)) ShowQuick(hot);
            return 0;
        }
        if (wp == kTrimTimer) {
            KillTimer(hwnd, kTrimTimer);
            if (trimArmed && wantUp && !Editing()) trimDue = true, Poke(); // done on a frame: a renewed device shows nothing until it has drawn
            return 0;
        }
        if (wp != kLyricTimer) break;
        KillTimer(hwnd, kLyricTimer);
        if (wantUp && !Editing()) Watch();
        return 0;
    case WM_NCHITTEST:
        if(entryPending||studioOpening||(model.contextualIsland&&(leaving||doneAfterPresent)))return HTTRANSPARENT;
        break;
    case WM_MOUSEACTIVATE:
        if(studio&&HIWORD(lp)==WM_LBUTTONDOWN)model.textFocusSuspended=false;
        return studio ? MA_ACTIVATE : MA_NOACTIVATE; // never the keyboard's while it's the pill: esc comes by hotkey. the widgets editor has a search to type in
    case WM_MOUSEWHEEL:
        if (peek.target > 0 && !Editing()) {
            auto a = Available();
            selected = a.list[(a.active + a.count + (GET_WHEEL_DELTA_WPARAM(wp) < 0 ? 1 : -1)) % a.count];
            Poke();
            return 0;
        }
        input.wheel += GET_WHEEL_DELTA_WPARAM(wp) / (float)WHEEL_DELTA;
        Poke();
        return 0;
    case WM_MOUSEHWHEEL: { // flicked sideways: it steps aside, as the island does
        if (editing || leaving || !onDodge) return 0;
        ULONGLONG now = GetTickCount64();
        if (now - flickAt > kFlickRestMs) flick = 0; // a new swipe
        flickAt = now;
        flick += GET_WHEEL_DELTA_WPARAM(wp) / (float)WHEEL_DELTA;
        if (std::fabs(flick) < 1) return 0; // a trackpad sends slivers
        flick = 0;
        onDodge(false);
        return 0;
    }
    case WM_MBUTTONDOWN:
        if (!editing && !leaving && onDodge) onDodge(false); // a middle click: out of the way for a few seconds
        return 0;
    case WM_MBUTTONUP:
        return 0;
    case WM_SYSKEYDOWN:
        if(editing&&!studio&&wp>=VK_LEFT&&wp<=VK_DOWN){EditKey(wp);return 0;}
        break;
    case WM_ACTIVATE:
        if(studio&&model.faceSearch&&LOWORD(wp)==WA_INACTIVE){model.textFocusSuspended=true;model.textEdit.pending=0;Poke();}
        break;
    case WM_KEYDOWN:
        if(studio&&model.faceSearch&&!model.textFocusSuspended){
            auto& e=model.EditFor(Model::kTextWidgets);
            const bool shift=GetKeyState(VK_SHIFT)<0,ctrl=GetKeyState(VK_CONTROL)<0;
            bool handled=true;
            if(wp==VK_LEFT||wp==VK_RIGHT)e.Move(model.faceQuery,wp==VK_RIGHT,shift,ctrl);
            else if(wp==VK_HOME||wp==VK_END)e.Set(model.faceQuery,wp==VK_HOME?0:model.faceQuery.size(),shift);
            else if(wp==VK_DELETE)e.Erase(model.faceQuery,true,ctrl);
            else handled=false;
            if(handled){Poke();return 0;}
        }
        // The studio can take keyboard focus. Handle Escape there too if a
        // global hotkey was unavailable, using the same search/back/finish path.
        if (editing && studio && wp == VK_ESCAPE) return Handle(WM_HOTKEY, kEscKey, 0);
        if (editing && !studio) { EditKey(wp); return 0; }
        break;
    case WM_CHAR:
        if(studio&&model.faceSearch&&!model.textFocusSuspended){
            cove::text_entry::Character(model.EditFor(Model::kTextWidgets),model.faceQuery,
                static_cast<wchar_t>(wp),Model::kFaceQueryMax,cove::text_entry::InputKind::Text,
                []{return sys::ClipText();},[](const auto& selected){return sys::CopyText(selected);});
            Poke();
        }
        return 0;
    case WM_SETCURSOR:
        SetCursor(LoadCursorW(nullptr, cursor));
        return TRUE;
    case WM_MOUSEMOVE: {
        if (!editing && !leaving && onDodge && (GetAsyncKeyState(VK_MENU) & 0x8000)) { // alt held over it: it lets the click through
            onDodge(true);
            return 0;
        }
        input.mouse = {GET_X_LPARAM(lp) / scale + windowView.x, GET_Y_LPARAM(lp) / scale + windowView.y};
        if (!tracking) {
            TRACKMOUSEEVENT tm = {sizeof(tm), TME_LEAVE, hwnd, 0};
            tracking = TrackMouseEvent(&tm) != FALSE;
        }
        if (!model.contextualIsland && !hot && wantUp && !Editing() && model.cfg.hoverOpen && !model.keyOnly && !(onApp && model.appKeyOnly)) {
            KillTimer(hwnd, kPeekClose);
            if (!peek.target) SetTimer(hwnd, kPeekDelay, (UINT)model.HoverDwell(model.peekDelay), nullptr);
        }
        if(!hot)relay=true; // full title can use the enlarged hover lane
        if (editing || !hot || peek.target > 0) hot = true, Poke();
        return 0;
    }
    case WM_MOUSELEAVE:
        KillTimer(hwnd, kPeekDelay);
        if (peek.target && !input.down) SetTimer(hwnd, kPeekClose, (UINT)(std::max)(1, model.cfg.closeMs), nullptr);
        tracking = hot = false;relay=true;
        input.mouse = {-1e6f, -1e6f};
        Poke();
        return 0;
    case WM_LBUTTONDBLCLK:
        if (!model.contextualIsland && model.islandDouble && wantUp && !Editing() && !QuickHit(input.mouse)) {
            KillTimer(hwnd, 5);
            if (model.islandDouble == 1) model.covePage = Model::kPgToday;
            else if (model.islandDouble == 2) model.covePage = Model::kPgShelf;
            else model.covePage = Model::kPgFind;
            if (onOpen) onOpen();
            return 0;
        }
        [[fallthrough]];
    case WM_LBUTTONDOWN:
        if(leaving||(model.contextualIsland&&(entryPending||studioOpening||doneAfterPresent)))return 0;
        if(model.contextualIsland&&!Editing()&&!HitNative(GET_X_LPARAM(lp),GET_Y_LPARAM(lp)))return 0;
        KillTimer(hwnd, kPeekDelay); // a click, not an expansion under a moving pointer
        SetCapture(hwnd);
        input.mouse = input.pressPos = {GET_X_LPARAM(lp) / scale + windowView.x, GET_Y_LPARAM(lp) / scale + windowView.y};
        quickDown = QuickHit(input.mouse);
        pressedActivity = Available().Current();
        input.pressed = input.down = true;
        Poke();
        return 0;
    case WM_LBUTTONUP: {
        const bool was = input.down;
        input.down = false; // release sends WM_CAPTURECHANGED synchronously
        if (GetCapture() == hwnd) ReleaseCapture();
        if (!was) return 0; // cancelled or stray release must not launch an action
        if(model.contextualIsland&&!Editing()&&!HitNative(GET_X_LPARAM(lp),GET_Y_LPARAM(lp))){Poke();return 0;}
        input.mouse = {GET_X_LPARAM(lp) / scale + windowView.x, GET_Y_LPARAM(lp) / scale + windowView.y};
        input.released = true;
        Poke();
        if (!Editing() && !leaving && was && drawnOnce) {
            const auto from=ToLocal(drawnPose,input.pressPos), to=ToLocal(drawnPose,input.mouse);
            const float k=TypeScale(drawnPose.thick), cy=drawnPose.thick/2;
            for(const Placed& it:placed) if(it.kind==Model::kWWeather&&!it.idle&&!it.text.empty()){
                const auto source=Rect(it.x+20*k,cy+1*k,(std::max)(0.f,it.w-20*k),12*k);
                if(Inside(source,from)&&Inside(source,to)){weather_credit::Open();quickDown=0;return 0;}
            }
        }
        if (!Editing() && was && peekRoom) {
            if (!hot) SetTimer(hwnd, kPeekClose, (UINT)(std::max)(1, model.cfg.closeMs), nullptr);
            if (quickDown) {
                if (QuickHit(input.mouse) == quickDown && pressedActivity == Available().Current()) QuickAction(quickDown);
                quickDown = 0;
                return 0;
            }
            if (onOpen && QuickHit(input.mouse) == 0) OpenClick();
            return 0;
        }
        if (!editing && !leaving && was && model.clip && drawnOnce) { // a click on the recording item keeps a clip instead of opening the panel
            D2D1_POINT_2F m = ToLocal(drawnPose, input.mouse);
            for (const Placed& it : placed)
                if (it.kind == Model::kDRecord && !it.idle && m.x >= it.x - 4 && m.x <= it.x + it.w + 4) {
                    model.ClipSave();
                    return 0;
                }
        }
        if (!editing && !leaving && was && drawnOnce) { // on the next event, once its call can be joined: straight into it
            D2D1_POINT_2F m = ToLocal(drawnPose, input.mouse);
            for (const Placed& it : placed)
                if (it.kind == Model::kDNext && !it.idle && m.x >= it.x - 4 && m.x <= it.x + it.w + 4) {
                    sys::cal::Next n = model.cals.NextUp(std::time(nullptr));
                    if (!n.CanJoin()) break;
                    sys::OpenUri(n.ev.link.c_str());
                    return 0;
                }
        }
        if (!editing && !leaving && was && onOpen && !model.keyOnly && !(onApp && model.appKeyOnly)) OpenClick();
        return 0;
    }
    case WM_CANCELMODE:
    case WM_CAPTURECHANGED:
        rightPressed=false;
        if (input.down) {
            input = {};
            quickDown = 0;
            pressedActivity = Quick::None;
            drag = Drag::None;
            moved = pressedOnBar = offPill = bareDown = false;
            ui.Forget(); // never turn capture loss into a click
            if (peek.target && !hot) SetTimer(hwnd, kPeekClose, (UINT)(std::max)(1, model.cfg.closeMs), nullptr);
            Poke();
        }
        if (msg == WM_CANCELMODE && GetCapture() == hwnd) ReleaseCapture();
        return 0;
    case WM_RBUTTONDOWN:
        rightPressed = !model.contextualIsland || HitNative(GET_X_LPARAM(lp),GET_Y_LPARAM(lp));
        return 0;
    case WM_RBUTTONUP:
        if (studio) input.rclick = true, Poke();
        if (!editing && !leaving && onEdit &&
            (!model.contextualIsland || (rightPressed && HitNative(GET_X_LPARAM(lp),GET_Y_LPARAM(lp))))) onEdit();
        rightPressed=false;
        return 0;
    case WM_HOTKEY:
        if (wp == kKeys && editing && !studio) {
            SetWindowLongPtrW(hwnd, GWL_EXSTYLE, GetWindowLongPtrW(hwnd, GWL_EXSTYLE) & ~WS_EX_NOACTIVATE);
            SetForegroundWindow(hwnd);
            SetFocus(hwnd);
            ui.Keyboard(true);
            ui.Tab(1);
            Poke();
            return 0;
        }
        if ((int)wp != kEscKey || !editing) return 0;
        if (studio && model.faceSearch) { // esc steps back: what's typed, then the search
            if (model.faceQuery.empty()) model.faceSearch = false;
            else model.faceQuery.clear();
            Poke();
            return 0;
        }
        Finish(studio);
        return 0;
    case WM_DPICHANGED:
    case WM_DISPLAYCHANGE:
        OnDisplayChange(screen);
        return 0;
    case WM_SETTINGCHANGE:
        if (wp == SPI_SETWORKAREA) {
            OnDisplayChange(screen);
            return 0;
        }
        if (wp == SPI_SETDESKWALLPAPER) {
            wallSmall.Reset();
            if (wallFor && !leaving) wallFor = 0, Poke(); // it wears the old one: read again. a backdrop fading out finishes with what it has
        }
        break;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

void DeskPill::Measure(HMONITOR on) {
    screen = on ? on : MonitorFromPoint({0, 0}, MONITOR_DEFAULTTOPRIMARY);
    MONITORINFO mi = {sizeof(mi)};
    if (!GetMonitorInfoW(screen, &mi)) {
        screen = MonitorFromPoint({0, 0}, MONITOR_DEFAULTTOPRIMARY);
        if (!GetMonitorInfoW(screen, &mi)) return;
    }
    placementId = sys::ScreenId(screen);
    placementEnabledNow=model.monitorPlacement;placementVersionNow=model.monitorPlacementVersion;
    RECT oldMon = monitor, oldWork = work;
    float oldScale = scale;
    monitor = mi.rcMonitor;
    work = mi.rcWork;
    if(model.haloReach>0)work.bottom=(std::min)(work.bottom,monitor.bottom-(LONG)model.haloReach);
    UINT dx = 96, dy = 96;
    scale = SUCCEEDED(GetDpiForMonitor(screen, MDT_EFFECTIVE_DPI, &dx, &dy)) ? dx / 96.0f : (hwnd ? GetDpiForWindow(hwnd) / 96.0f : 1.0f);
    MW = (monitor.right - monitor.left) / scale;
    MH = (monitor.bottom - monitor.top) / scale;
    if (!editing) { // the saved values; while editing the working copy is what counts
        spec.edge = model.deskEdge, spec.pos = (float)model.deskPos;
        spec.shape[0] = {(float)model.deskLen, (float)model.deskGap, model.deskFloat != 0, (float)model.deskThick, (float)model.deskCurve};
        spec.shape[1] = {(float)model.deskLenApps, (float)model.deskGapApps, model.deskFloatApps != 0, (float)model.deskThickApps, (float)model.deskCurveApps};
        spec.apps = model.deskApps != 0, spec.desk = model.deskPill != 0, spec.fill = model.deskFill, spec.fillApps = model.deskFillApps, spec.items = model.deskItems;
        spec.itemsOther = model.deskItemsApps, spec.split = model.deskSplit != 0, itemsCtx = 0;
        spec.hideNext = model.deskNextHide != 0;
        spec.mid = model.deskMid, spec.midOther = model.deskSplit ? model.deskMidApps : model.deskMid;
        if (model.contextualIsland) {
            spec.edge=model.Edge(); spec.pos=(float)model.MonitorPosition(placementId,false); spec.shape[0]={(float)model.MonitorWidth(placementId,false),(float)model.islandGap,model.islandFloat!=0,(float)model.islandHeight,(float)model.islandCurve};
            const bool explicitApp=model.MonitorWidthExplicit(placementId,true);
            spec.shape[1]={(float)(explicitApp?model.MonitorWidth(placementId,true):std::min(model.MonitorWidth(placementId,false),360)),(float)model.IslandGapFor(true),model.IslandFloatFor(true)!=0,(float)model.IslandHeightFor(true),(float)model.IslandCurveFor(true)};
            spec.appPos=(float)model.MonitorPosition(placementId,true);spec.appAuto=!explicitApp;
            spec.fill=model.islandMaterial;spec.fillApps=model.IslandMaterialFor(true);
            spec.apps=spec.desk=true; spec.split=model.islandCustom!=0;
            spec.deskPinned=model.pillDesk!=0;spec.appPinned=model.contextPin!=0;
            spec.items=model.IslandLayout(false);spec.itemsOther=model.IslandLayout(true);
            spec.mid=spec.split?Model::kMidAuto:Model::kMidNone;spec.midOther=spec.mid;
        }
        DropAppItems();
        bool due = dirty;
        SyncItems(); // back to the set that's showing: left on the desktop's, Watch saw a change over an app every time
        dirty = due; // measured each second or two: not a reason to draw by itself
    }
    relay = true; // the saved items may not be the ones laid out
    bool hadMonitor = oldMon.right > oldMon.left && oldMon.bottom > oldMon.top;
    const bool physicalChanged=hadMonitor&&((oldScale>0&&oldScale!=scale)||!EqualRect(&oldMon,&monitor));
    const bool changed=physicalChanged||(hadMonitor&&!EqualRect(&oldWork,&work));
    if (changed && wantUp && !editing) {
        // Restoring the drawer may change the work area. That is a placement
        // update, not a reason to drop the still-presented compact surface.
        if(physicalChanged||!model.contextualIsland)FreeDev();
        rest = Goal();
        FitWindow();
        SampleInk();
        inkDark = inkGoal;
        Poke();
    }
}

void DeskPill::OnDisplayChange(HMONITOR on) {
    HMONITOR tgt = on ? on : screen;
    if (Editing()) {
        const RECT beforeMonitor=monitor;const float beforeScale=scale;
        Measure(tgt);
        if(!model.contextualIsland||!EqualRect(&beforeMonitor,&monitor)||beforeScale!=scale)FreeDev();
        FitWindow();
        Poke();
        return;
    }
    shapeShift = false;
    // A saved edge/anchor is not a graphics device loss. Contextual Measure
    // already handles genuine monitor/DPI/work-area changes. Keep the current
    // image/presenter through an ordinary placement update.
    Measure(tgt);
    if(!model.contextualIsland)FreeDev();
    rest = Goal();
    if (wantUp) {
        FitWindow();
        SampleInk();
        inkDark = inkGoal;
        Poke();
    }
}

void DeskPill::SyncItems() {
    int want=model.contextualIsland?Ctx():spec.split?Ctx():0;
    if (want == itemsCtx) return;
    std::swap(spec.items, spec.itemsOther);
    std::swap(spec.mid, spec.midOther); // the middle goes with its set
    itemsCtx = want;
    Poke();
}

void DeskPill::DropAppItems() {
    if (!spec.apps) spec.items.erase(std::remove(spec.items.begin(), spec.items.end(), (int)Model::kWTitle), spec.items.end()); // desktop only: there's never a window to name
}

void DeskPill::Span(int edge, float& lo, float& hi) const {
    if (edge == 0) lo = 0, hi = MW;
    else lo = (work.top - monitor.top) / scale, hi = (work.bottom - monitor.top) / scale; // a side keeps clear of the taskbars
}

DeskPill::Pose DeskPill::Goal(int which,float forcedWidth) const {
    const Spec::Shape& s = spec.shape[which && (model.contextualIsland || spec.apps || Editing()) ? 1 : 0];
    float lo, hi;
    Span(spec.edge, lo, hi);
    Pose p;
    p.thick = s.thick;
    p.curve = s.curve;
    p.len = (std::max)(0.f, (std::min)(s.len, hi - lo - 2 * kEdgeRoom));
    if(model.contextualIsland&&!editing&&!studio)p.len=std::min(forcedWidth>0?forcedWidth:
        (float)model.IslandDisplayWidth(which!=0,samplingLyric?&frameLyric:nullptr,placementId,hot&&which==Ctx()),std::max(0.f,hi-lo-2*kEdgeRoom));
    float anchorLen=model.contextualIsland?(which?(spec.appAuto?spec.shape[0].len:spec.shape[1].len):spec.shape[0].len):p.len;
    float position=model.contextualIsland&&which?spec.appPos:spec.pos;
    float along=cove::AnchorAlong(lo,hi,anchorLen,position,kEdgeRoom),gap=s.floats?s.gap:0;
    // Retain the user's anchor where possible; a long lyric may extend the body
    // beyond the saved width, so keep the *actual* body inside the active monitor.
    if(model.contextualIsland&&!editing&&!studio)
        along=cove::IslandBodyCenter(lo,hi,anchorLen,p.len,position,kEdgeRoom);
    p.flat = s.floats ? 0.0f : 1.0f;
    if (spec.edge == 0) p.ax = along, p.ay = gap, p.angle = 0;
    else if (spec.edge == 1) p.ax = gap, p.ay = along, p.angle = -90;
    else p.ax = MW - gap, p.ay = along, p.angle = 90;
    return p;
}

D2D1_RECT_F DeskPill::Reach(float pad) const {
    D2D1_RECT_F a = Box(Goal(0), pad);
    if (!model.contextualIsland && !spec.apps) return a;
    D2D1_RECT_F b = Box(Goal(1), pad);
    return {(std::min)(a.left, b.left), (std::min)(a.top, b.top), (std::max)(a.right, b.right), (std::max)(a.bottom, b.bottom)};
}

bool DeskPill::StepRest(float dt) {
    Pose g = Goal();
    // Hold the old body during an outgoing line's fade. After the blend
    // finishes, the short line keeps its size and the body eases inward.
    if(model.contextualIsland&&!Editing()&&!model.InstantMotion()&&samplingLyric&&
       (midFading||(midLastOn&&midLast.kind==Model::kDLyrics&&frameLyric!=midLast.text&&(!frameLyric.empty()||midLast.text!=L"\u266a")))&&
       rest.len>g.len){g.len=rest.len;g.ax=rest.ax;g.ay=rest.ay;}
    if(model.contextualIsland&&!Editing()&&std::fabs(rest.len-g.len)>1){
        auto goalBounds=Box(g,kPad);
        if(!shapeShift||goalBounds.left<view.x-.5f||goalBounds.right>view.x+bufW/scale+.5f||goalBounds.top<view.y-.5f||goalBounds.bottom>view.y+bufH/scale+.5f){
            shapeShift=true;FitWindow();
        }
    }
    bool calm = model.reduceMotion != 0, moving = false;
    if (model.contextualIsland && (calm || model.coveMotion==2)) {
        rest=g;
        if(shapeShift) shapeShift=false,FitWindow();
        return false;
    }
    float rate = calm ? 200.0f : model.contextualIsland ? 18.f : kShapeRate;
    moving = anim::Approach(rest.ax, g.ax, rate, dt, 0.02f) || moving;
    moving = anim::Approach(rest.ay, g.ay, rate, dt, 0.02f) || moving;
    moving = anim::Approach(rest.len, g.len, rate, dt, 0.02f) || moving;
    moving = anim::Approach(rest.curve, g.curve, calm ? 200.f : kShapeRate, dt, 0.05f) || moving;
    moving = anim::Approach(rest.flat, g.flat, calm ? 200.0f : kShapeFlat, dt, 0.004f) || moving;
    moving = anim::Approach(rest.thick, g.thick, rate, dt, 0.02f) || moving; // each place has its own: it swells or slims as it goes over
    rest.angle = g.angle;
    if (!moving && shapeShift) shapeShift = false, FitWindow(); // settled: an empty window would only be in the way of clicks
    return moving;
}

D2D1_MATRIX_3X2_F DeskPill::Local(const Pose& p) const {
    return D2D1::Matrix3x2F::Rotation(p.angle) * D2D1::Matrix3x2F::Translation(p.ax - view.x, p.ay - view.y); // the same drawing on any edge: type reads along it, its foot away from the edge
}

D2D1_POINT_2F DeskPill::ToLocal(const Pose& p, D2D1_POINT_2F s) const {
    float a = p.angle * 3.14159265f / 180, cs = std::cos(a), sn = std::sin(a), dx = s.x - p.ax, dy = s.y - p.ay;
    return {dx * cs + dy * sn, -dx * sn + dy * cs};
}

D2D1_RECT_F DeskPill::Box(const Pose& p, float pad) const {
    float x0 = -p.len / 2 - pad, x1 = p.len / 2 + pad, y0 = -pad, y1 = p.thick + pad;
    D2D1_RECT_F r = {1e9f, 1e9f, -1e9f, -1e9f};
    float a = p.angle * 3.14159265f / 180, cs = std::cos(a), sn = std::sin(a);
    for (D2D1_POINT_2F q : {D2D1_POINT_2F{x0, y0}, D2D1_POINT_2F{x1, y0}, D2D1_POINT_2F{x0, y1}, D2D1_POINT_2F{x1, y1}}) {
        float sx = p.ax + q.x * cs - q.y * sn, sy = p.ay + q.x * sn + q.y * cs;
        r.left = (std::min)(r.left, sx), r.right = (std::max)(r.right, sx), r.top = (std::min)(r.top, sy), r.bottom = (std::max)(r.bottom, sy);
    }
    r.left = (std::max)(r.left, 0.0f), r.top = (std::max)(r.top, 0.0f), r.right = (std::min)(r.right, MW), r.bottom = (std::min)(r.bottom, MH);
    return r;
}

void DeskPill::Aside(bool on, bool hoverReturn) {
    if (on == aside || !hwnd) return;
    aside = on;
    if (on) {
        if (GetCapture() == hwnd) ReleaseCapture();
        input.down = false;
        tracking = hot = false;relay=true;
        input.mouse = {-1e6f, -1e6f};
        HRGN rg = CreateRectRgn(0, 0, 0, 0);
        if (rg && !SetWindowRgn(hwnd, rg, TRUE)) DeleteObject(rg); // the system owns rg once it's set
    } else {
        lastRegion[0].x = LONG_MIN;
        if(wantUp && !Editing()) {
            // The empty native region remains until ShapeRegion installs the
            // first matching presented frame. Reuse normal compact motion
            // only for Alt hover; explicit capture/away restore never starts
            // a new animation and never exposes an unshaped buffer.
            if(hoverReturn){
                appear.value=(model.InstantMotion()||model.HighContrast())?appear.target:0.f;appear.vel=0.f;lastFrame=0;
            }
        } else if(!model.contextualIsland) SetWindowRgn(hwnd, nullptr, TRUE);
        // A contextual monitor-sized HWND must stay clipped even if its hide
        // is still finishing; never reveal an unshaped input surface.
    }
    Poke();
}

bool DeskPill::HitNative(int x,int y) const {
    if(!hwnd||!wantUp||aside||!drawnOnce||doneAfterPresent||!IsWindowVisible(hwnd))return false;
    HRGN r=CreateRectRgn(0,0,0,0);
    bool hit=r&&GetWindowRgn(hwnd,r)!=ERROR&&PtInRegion(r,x,y);
    if(r)DeleteObject(r);
    return hit;
}

bool DeskPill::MouseOn() const {
    POINT p{};
    return GetCursorPos(&p)&&MouseOnAt(p);
}

bool DeskPill::MouseOnAt(POINT p) const {
    RECT r{};
    if (!hwnd || !IsWindowVisible(hwnd) || !GetWindowRect(hwnd, &r) || !PtInRect(&r,p)) return false;
    HRGN region=CreateRectRgn(0,0,0,0);
    bool inside=region && GetWindowRgn(hwnd,region)!=ERROR && PtInRegion(region,p.x-r.left,p.y-r.top);
    if(region) DeleteObject(region);
    return inside;
}

bool DeskPill::MouseApproaching() const {
    POINT p{};
    const bool known=GetCursorPos(&p)!=FALSE;
    return MouseApproachingAt(p,known);
}

bool DeskPill::MouseApproachingAt(POINT p,bool cursorKnown) const {
    if(!model.contextualIsland||!hwnd||!wantUp||aside||Editing())return false;
    if(GetCapture()==hwnd)return true;
    if(!cursorKnown)return false;
    const auto goal=Goal();
    if(goal.flat>=.5f)return false;
    const auto box=Box(goal,0);
    return cove::FloatingIslandApproach(spec.edge,(p.x-monitor.left)/scale,(p.y-monitor.top)/scale,
                                       MW,MH,box.left,box.top,box.right,box.bottom);
}

RECT DeskPill::Spot(HMONITOR on) {
    if (!Editing()) Measure(on);
    D2D1_RECT_F b = Reach(0); // both shapes: looking under only the one it has now, it could flip between them for ever
    return {monitor.left + (LONG)std::floor(b.left * scale), monitor.top + (LONG)std::floor(b.top * scale), monitor.left + (LONG)std::ceil(b.right * scale), monitor.top + (LONG)std::ceil(b.bottom * scale)};
}

D2D1_RECT_F DeskPill::BufferBounds() const {
    if(Editing())return {0,0,MW,MH};
    // Never move or resize the compositor's swapchain for each lyric.
    // Reserve the maximum permitted body at the saved anchor, not an
    // entire desktop. ShapeRegion trims the live hit area every frame.
    const bool reserve=model.contextualIsland&&model.PillLyrics();
    auto b=reserve?Box(Goal(Ctx(),800.f),kPad):shapeShift?Reach(kPad):Box(Goal(),kPad);
    if(shapeShift){auto old=Box(rest,kPad);b={std::min(b.left,old.left),std::min(b.top,old.top),std::max(b.right,old.right),std::max(b.bottom,old.bottom)};}
    return b;
}
std::wstring DeskPill::CurrentLyric() const {
    int icon=0;return samplingLyric?frameLyric:model.DeskItemText(Model::kDLyrics,icon);
}
void DeskPill::FitWindow() {
    D2D1_RECT_F b = BufferBounds();
    if (editing) lastRegion[0].x = LONG_MIN; // retain the old shape until its replacement frame
    else if (peekRoom) {
        auto q = Box(QuickPose(Goal(), 1), kPad);
        b = {std::min(b.left, q.left), std::min(b.top, q.top), std::max(b.right, q.right), std::max(b.bottom, q.bottom)};
    }
    if (editing) devWide = true; // whole-screen buffers: the driver keeps pools that size until the device goes
    if (devWide && dev && dev->d2d) dev->d2d->SetMaximumTextureMemory(editing ? kEditTexMem : kTexMem); // only from the pill with the editor: the others share the device
    const auto previousView=view;
    view = {std::floor(b.left * scale) / scale, std::floor(b.top * scale) / scale};
    const int w = (int)std::ceil((b.right - view.x) * scale), h = (int)std::ceil((b.bottom - view.y) * scale);
    fitW=(UINT)(std::max)(w,1);fitH=(UINT)(std::max)(h,1);
    // In contextual mode a region-clipped NOREDIRECTIONBITMAP HWND keeps a
    // stable monitor origin across editor entry and Done. The swapchain is
    // still compact outside the editor. No async WUC/Win32 origin race:
    // offset and brush are installed together after the new frame presents.
    windowView=model.contextualIsland?D2D1_POINT_2F{}:view;
    const int px=monitor.left+(int)std::lround(windowView.x*scale), py=monitor.top+(int)std::lround(windowView.y*scale);
    const int ww=model.contextualIsland?(int)(monitor.right-monitor.left):w, wh=model.contextualIsland?(int)(monitor.bottom-monitor.top):h;
    RECT oldWindow{}; GetWindowRect(hwnd,&oldWindow);
    if(oldWindow.left!=px||oldWindow.top!=py||oldWindow.right-oldWindow.left!=ww||oldWindow.bottom-oldWindow.top!=wh)
        SetWindowPos(hwnd, HWND_TOPMOST, px, py, ww, wh, SWP_NOACTIVATE|SWP_NOOWNERZORDER);
    if(ctx){
        const bool changed=fitW!=bufW||fitH!=bufH||view.x!=previousView.x||view.y!=previousView.y;
        const bool ok=model.contextualIsland&&changed?SizeReplacement(fitW,fitH):SizeBuffers(fitW,fitH);
        if(!ok)FreeDev();
    }
}

bool DeskPill::SizeBuffers(UINT w, UINT h) {
    if (w == bufW && h == bufH && buf) return true;
    ctx->SetTarget(nullptr);
    buf.Reset();
    ComPtr<IDXGISurface> surface;
    D2D1_BITMAP_PROPERTIES1 bp = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96 * scale, 96 * scale);
    if (FAILED(swap->ResizeBuffers(2, w, h, DXGI_FORMAT_B8G8R8A8_UNORM, DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT)) || FAILED(swap->GetBuffer(0, IID_PPV_ARGS(&surface))) ||
        FAILED(ctx->CreateBitmapFromDxgiSurface(surface.Get(), &bp, &buf)))
        return false;
    bufW = w, bufH = h;
    ctx->SetTarget(buf.Get());
    ctx->SetDpi(96 * scale, 96 * scale);
    return true;
}

bool DeskPill::SizeReplacement(UINT w,UINT h) {
    DXGI_SWAP_CHAIN_DESC1 desc{};
    desc.Width=w;desc.Height=h;desc.Format=DXGI_FORMAT_B8G8R8A8_UNORM;desc.SampleDesc.Count=1;
    desc.BufferUsage=DXGI_USAGE_RENDER_TARGET_OUTPUT;desc.BufferCount=2;desc.SwapEffect=DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
    desc.AlphaMode=DXGI_ALPHA_MODE_PREMULTIPLIED;desc.Flags=DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT;
    ComPtr<IDXGISwapChain1> chain;ComPtr<IDXGISwapChain2> next;ComPtr<IDXGISurface> surface;ComPtr<ID2D1Bitmap1> nextBuf;
    if(FAILED(dev->factory->CreateSwapChainForComposition(dev->d3d.Get(),&desc,nullptr,&chain))||FAILED(chain.As(&next))||FAILED(next->GetBuffer(0,IID_PPV_ARGS(&surface))))return false;
    const auto props=D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_TARGET|D2D1_BITMAP_OPTIONS_CANNOT_DRAW,D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM,D2D1_ALPHA_MODE_PREMULTIPLIED),96*scale,96*scale);
    if(FAILED(ctx->CreateBitmapFromDxgiSurface(surface.Get(),&props,&nextBuf)))return false;
    next->SetMaximumFrameLatency(1);
    if(frameWait)CloseHandle(frameWait);
    frameWait=next->GetFrameLatencyWaitableObject();
    ctx->SetTarget(nullptr);buf=nextBuf;swap=next;bufW=w;bufH=h;ctx->SetTarget(buf.Get());ctx->SetDpi(96*scale,96*scale);
    swapPending=true;return true;
}

bool DeskPill::EnsureDev() {
    if (!dev) dev = std::make_shared<SharedDev>();
    if (ctx && devGen != dev->gen) {
        FreeDev();
    }
    const bool wantGlass=model.contextualIsland && FillNow()==kFillGlass && !studio;
    hostGlassWanted=wantGlass;
    if (ctx) {if(wantGlass)HostBackdrop(true);return true;} // disable only after the opaque/clear frame presents
    if (!dev->Ok() && !MakeDevice()) return false;
    devGen = dev->gen;
    if (!MakeSwap()) {
        FreeDev();
        return false;
    }
    if(model.contextualIsland&&!hostGlassRejected){
        if(CreateHostGlass()){HostBackdrop(wantGlass);return true;}
        hostGlassRejected=true;
    }
    if (FAILED(dev->dcomp->CreateTargetForHwnd(hwnd, TRUE, &target)) || FAILED(dev->dcomp->CreateVisual(&visual)) ||
        FAILED(target->SetRoot(visual.Get())) || (!model.contextualIsland&&FAILED(visual->SetContent(swap.Get()))) || FAILED(dev->dcomp->Commit())) {
        FreeDev();
        return false;
    }
    if(model.contextualIsland)swapPending=true;
    return true;
}

bool DeskPill::MakeDevice() {
    ComPtr<IDCompositionDesktopDevice> keep = dev->dcomp; // composition isn't tied to a d3d device: a renewed pill keeps its window's
    dev->Reset();
    dev->dcomp = keep;
    UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT | D3D11_CREATE_DEVICE_SINGLETHREADED | D3D11_CREATE_DEVICE_PREVENT_INTERNAL_THREADING_OPTIMIZATIONS; // fewer driver threads, as the panel's
    if (FAILED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, flags, nullptr, 0, D3D11_SDK_VERSION, &dev->d3d, nullptr, nullptr)) &&
        FAILED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, flags, nullptr, 0, D3D11_SDK_VERSION, &dev->d3d, nullptr, nullptr))) {
        dev->Reset();
        return false;
    }
    ComPtr<IDXGIDevice> dxgi;
    ComPtr<IDXGIAdapter> adapter;
    if (FAILED(dev->d3d.As(&dxgi)) || FAILED(gfx::D2D()->CreateDevice(dxgi.Get(), &dev->d2d)) ||
        FAILED(dxgi->GetAdapter(&adapter)) || FAILED(adapter->GetParent(IID_PPV_ARGS(&dev->factory))) ||
        (!dev->dcomp && FAILED(DCompositionCreateDevice2(nullptr, IID_PPV_ARGS(&dev->dcomp))))) {
        dev->Reset();
        return false;
    }
    dev->d2d->SetMaximumTextureMemory(Editing() ? kEditTexMem : kTexMem);
    dev->gen++;
    return true;
}

bool DeskPill::RenewDev() {
    if (!ctx || !swap || (!visual&&!hostGlass) || !dev || !dev->Ok() || dev.use_count() > 1) return false; // other screens' pills draw on it too: it stays
    // The previous surface remains owned by its visual until replacement presents.
    swapPending=true;
    ctx->SetTarget(nullptr);
    ui.Forget();
    canvas.reset(); // everything made on the old device goes with it
    body.Reset();
    bodyLen = -1;
    wall.Reset();
    wallBlur.Reset();
    wallFor = 0;
    buf.Reset();
    if (frameWait) CloseHandle(frameWait), frameWait = nullptr;
    swap.Reset();
    ctx.Reset();
    bufW = bufH = 0;
    if (MakeDevice()) { // the old device went in there: the driver's pools with it
        devGen = dev->gen;
        if (MakeSwap()) return true;
    }
    FreeDev(); // half torn down: the next EnsureDev builds it the usual way
    return false;
}

bool DeskPill::MakeSwap() {
    RECT wr{};
    GetClientRect(hwnd, &wr);
    DXGI_SWAP_CHAIN_DESC1 d = {};
    d.Width = model.contextualIsland?fitW:(UINT)(std::max)(wr.right, 1L);
    d.Height = model.contextualIsland?fitH:(UINT)(std::max)(wr.bottom, 1L);
    d.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    d.SampleDesc.Count = 1;
    d.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    d.BufferCount = 2;
    d.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
    d.AlphaMode = DXGI_ALPHA_MODE_PREMULTIPLIED;
    d.Flags = DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT;
    ComPtr<IDXGISwapChain1> sc;
    if (FAILED(dev->d2d->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, &ctx)) ||
        FAILED(dev->factory->CreateSwapChainForComposition(dev->d3d.Get(), &d, nullptr, &sc)) ||
        FAILED(sc.As(&swap)))
        return false;
    swap->SetMaximumFrameLatency(1);
    frameWait = swap->GetFrameLatencyWaitableObject();
    bufW = bufH = 0;
    if (!SizeBuffers(d.Width, d.Height)) return false;
    ctx->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
    canvas = std::make_unique<Canvas>(ctx.Get());
    body.Reset();
    bodyLen = -1;
    return true;
}

void DeskPill::FreeDev() {
    ReleaseHostGlass();
    swapPending=false;glassBlend=0.f;
    if (ctx) ctx->SetTarget(nullptr);
    ui.Forget();
    canvas.reset();
    body.Reset();
    wall.Reset();
    wallBlur.Reset();
    wallFor = 0;
    buf.Reset();
    if (visual) visual->SetContent(nullptr);
    if (dev && dev->dcomp) dev->dcomp->Commit();
    visual.Reset();
    target.Reset();
    swap.Reset();
    if (frameWait) CloseHandle(frameWait), frameWait = nullptr;
    ctx.Reset();
    bufW = bufH = 0;
}

void DeskPill::LoadWall(bool sharp) {
    int want = sharp ? 2 : 1;
    if (wallFor >= want || !ctx) return;
    wallFor = want;
    std::wstring path;
    wall.Reset();
    wallBlur.Reset();
    wallPos = DWPOS_FILL;
    if (!WallInfo(monitor, path, wallPos, wallColor)) { // a plain color: the backdrop and the glass use that
        wallSmall.Reset();
        return;
    }
    std::wstring key = FileKey(path);
    bool stale = !wallSmall || key != wallKey;
    if (sharp) {
        UINT most = (UINT)(std::max)(monitor.right - monitor.left, monitor.bottom - monitor.top);
        ComPtr<IWICBitmapSource> src = Within(gfx::DecodeFile(path.c_str(), most), most); // never more pixels than the screen has
        if (!src || FAILED(ctx->CreateBitmapFromWicBitmap(src.Get(), nullptr, &wall))) return;
        D2D1_SIZE_U s = wall->GetPixelSize();
        wallSize = {(float)s.width, (float)s.height};
        if (stale) wallSmall = SmallWall(src); // from these pixels: the file isn't read twice
    } else if (stale) {
        wallSmall = SmallWall(gfx::DecodeFile(path.c_str(), kGlassMaxPx));
    }
    if (stale) wallKey = std::move(key);
    ComPtr<ID2D1Bitmap1> tiny; // only its blur is needed from here on
    if (!wallSmall || FAILED(ctx->CreateBitmapFromWicBitmap(wallSmall.Get(), nullptr, &tiny))) return;
    D2D1_SIZE_U s = tiny->GetPixelSize();
    if (!sharp) wallSize = {(float)s.width, (float)s.height};
    wallBlur = gfx::BakeBlur(ctx.Get(), tiny.Get(), kBlurSigma * (float)(std::max)(s.width, s.height) / kBlurSigmaPx);
}

D2D1_RECT_F DeskPill::WallRect() const { // in screen dips
    if (wallSize.width <= 0 || wallPos == DWPOS_STRETCH) return {0, 0, MW, MH};
    float sx = MW / wallSize.width, sy = MH / wallSize.height, k = wallPos == DWPOS_FIT ? (std::min)(sx, sy) : (std::max)(sx, sy); // fit shows it all; fill, span and the rest cover the screen
    float w = wallSize.width * k, h = wallSize.height * k;
    return Rect((MW - w) / 2, (MH - h) / 2, w, h);
}

void DeskPill::SampleInk() {
    if (FillNow() != kFillClear) return;
    D2D1_RECT_F b = Box(Goal(), 0), r;
    constexpr float kOff = 3, kBand = 10;
    if (spec.edge == 0) r = {b.left, b.bottom + kOff, b.right, b.bottom + kOff + kBand}; // a thin band along its whole length, on its open side: as close as it gets to what's under it without reading its own ink
    else if (spec.edge == 1) r = {b.right + kOff, b.top, b.right + kOff + kBand, b.bottom};
    else r = {b.left - kOff - kBand, b.top, b.left - kOff, b.bottom};
    float lum = sys::Brightness({monitor.left + (LONG)(r.left * scale), monitor.top + (LONG)(r.top * scale), monitor.left + (LONG)(r.right * scale), monitor.top + (LONG)(r.bottom * scale)});
    float was = inkGoal;
    inkGoal = was > 0.5f ? (lum < kInkToWhite ? 0.0f : 1.0f) : (lum > kInkToBlack ? 1.0f : 0.0f);
    if (inkGoal != was) Poke();
}

void DeskPill::Text(int kind, std::wstring& text, int& icon, bool& idle) const {
    icon = 0;
    text = model.DeskItemText(kind, icon);
    if(model.contextualIsland && ((kind==Model::kWCpu && !model.cpuHist.Version()) || (kind==Model::kWRam && !model.ramHist.Version()))){
        text.clear();icon=0;
    }
    if (!Editing() && !model.contextualIsland && kind == Model::kDClock && model.activityBubble && model.Activity() != Model::kActNone && Has(Model::kDMark) && !Has(Model::kDTimer))
        text = model.ActivityText();
    if (!Editing() && !model.contextualIsland && kind == Model::kDMark && model.activityBubble && model.Activity() != Model::kActNone)
        icon = model.Activity() == Model::kActTimer ? glyph::Timer : model.Activity() == Model::kActFocus ? glyph::Eco : glyph::Watch;
    idle = text.empty() && icon == 0;
    if (kind == Model::kDMusic && !idle) text = PresentedSong();
}

float DeskPill::ItemW(int kind, const std::wstring& text, int icon, bool idle, float thick) {
    float k = TypeScale(thick);
    if (kind == Model::kDMark) return 23 * k;
    if (!idle && kind == Model::kDCover) return thick - kArtInset;
    if (!idle && kind == Model::kDBars) return (kBarStep * (kBarCount - 1) + kBarW) * k;
    if (!idle && kind == Model::kWWeather && !text.empty())
        return 20*k + (std::max)(canvas->Measure(text,Weight::Medium,11.5f*k),canvas->Measure(weather_credit::kLabel,Weight::Medium,9.5f*k)) + 2;
    return (icon ? 15 * k + (text.empty() ? 0 : 5 * k) : 0) + (text.empty() ? 0 : canvas->Measure(text, Weight::Medium, 11.5f * k));
}

bool DeskPill::Has(int kind) const {
    if (!model.contextualIsland) return In(spec.items, kind);
    return In(ContentItems(),kind);
}

std::vector<int> DeskPill::ContentItems() const {
    if (!model.contextualIsland) return spec.items;
    using M=Model;
    const bool idlePreview=Editing()&&previewIdle;
    const auto selectedItems=Editing()?spec.items:model.IslandLayout(onApp);
    // Placement mode is an editable inventory, independent of live data.
    if(Editing()&&previewIdle&&spec.split){
        auto items=selectedItems;std::erase(items,(int)M::kDLayoutPivot);
        return items;
    }
    const bool custom=Editing()?spec.split:model.islandCustom!=0;
    auto mediaSelected=[&](int kind){return custom?In(selectedItems,kind):model.IslandMediaSelected(Ctx()!=0,kind);};
    const bool musicNow=!idlePreview&&model.hasTrack&&model.track.playing&&!model.track.title.empty();
    const bool playing=musicNow&&mediaSelected(M::kDMusic);
    const bool lyric=musicNow&&mediaSelected(M::kDLyrics);
    const bool mediaActive=musicNow&&(mediaSelected(M::kDMusic)||mediaSelected(M::kDLyrics)||(custom&&(mediaSelected(M::kDCover)||mediaSelected(M::kDBars))));
    const bool running=!idlePreview&&model.activityBubble&&(model.timerOn||model.focusOn||model.swOn||model.swAccum);
    const bool appContext=Ctx()!=0;
    std::vector<int> items;
    if(!appContext || (!mediaActive&&!running)){
        for(int kind:selectedItems)
            if(kind!=M::kDMusic&&kind!=M::kDLyrics&&kind!=M::kDCover&&kind!=M::kDBars&&kind!=M::kDTimer&&kind!=M::kDLayoutPivot&&(kind!=M::kDRecord||model.GameEnabled()))items.push_back(kind);
    }
    if(mediaActive){
        if(mediaSelected(M::kDCover))items.push_back(M::kDCover);
        if(playing)items.push_back(M::kDMusic);
        if(mediaSelected(M::kDBars))items.push_back(M::kDBars);
    }
    if(lyric)items.push_back(M::kDLyrics); // do not force a disabled Music widget back on
    if(running){
        if(model.timerOn)items.push_back(M::kDLiveTimer);
        if(model.focusOn)items.push_back(M::kDLiveFocus);
        if(model.swOn||model.swAccum)items.push_back(M::kDLiveWatch);
    }
    if(items.empty())items.push_back(M::kDClock);
    return items;
}

const std::wstring& DeskPill::PresentedRawSong(bool* music) const {
    const auto now=GetTickCount64();
    const auto& current=model.track.title;
    const bool carry=dev&&dev->outgoingCover&&dev->coverSource==model.track.sourceId&&dev->coverGap.Carry(now)&&model.hasTrack&&model.track.playing;
    const bool old=carry&&!dev->outgoingTitle.empty();
    if(music)*music=old?dev->outgoingMusic:model.track.music;
    return old?dev->outgoingTitle:current;
}

std::wstring DeskPill::PresentedSong() const {
    bool music=false;
    const auto& raw=PresentedRawSong(&music);
    return cove::tracktitle::Display(raw,music);
}

void DeskPill::SyncCover() {
    if (!dev) return;
    const auto& tr=model.track;
    const auto& bytes=tr.cover;
    const bool active=Has(Model::kDCover)&&model.hasTrack&&tr.status!=sys::Playback::Stopped;
    const uint64_t recording=active?tr.recordingId:0;
    const auto id=cove::UsableArtworkId(active&&bytes&&!bytes->empty()?tr.coverId:0,recording,dev->acceptedCoverId,dev->acceptedCoverRecording);
    const bool same=active?dev->coverSource==tr.sourceId:dev->coverSource.empty();
    const uint64_t now=GetTickCount64();
    if((dev->outgoingCover&&dev->coverGap.Deadline()&&!dev->coverGap.Pending(now))||(dev->coverFadeAt&&now-dev->coverFadeAt>=180)){
        dev->outgoingCover.Reset();dev->outgoingTitle.clear();dev->coverFadeAt=0;relay=true;
    }
    dev->coverGap.Observe(recording,same&&!tr.sourceId.empty(),id!=0,active&&tr.playing&&!model.InstantMotion()&&!model.HighContrast(),now);
    const uint64_t deadline=dev->coverGap.Pending(now)?dev->coverGap.Deadline():0;
    if(deadline!=coverWaitAt){
        if(coverWaitAt)KillTimer(hwnd,kCoverWaitTimer);
        coverWaitAt=deadline;
        if(deadline)SetTimer(hwnd,kCoverWaitTimer,static_cast<UINT>(deadline-now),nullptr);
    }
    const bool motion=active&&same&&!tr.sourceId.empty()&&tr.playing&&!model.InstantMotion()&&!model.HighContrast();
    if(!motion){dev->outgoingCover.Reset();dev->outgoingTitle.clear();dev->coverFadeAt=0;}
    if(id==dev->coverId&&recording==dev->coverRecording&&same)return;
    if(motion&&dev->cover&&(id||dev->coverGap.Carry(now))){dev->outgoingCover=dev->cover;dev->outgoingTitle=dev->coverTitle;dev->outgoingMusic=dev->coverMusic;}
    else if(!motion||(!id&&!dev->coverGap.Carry(now))){dev->outgoingCover.Reset();dev->outgoingTitle.clear();}
    dev->coverFadeAt=0;relay=true;
    dev->coverId=id;dev->coverRecording=recording;dev->coverSource=active?tr.sourceId:std::wstring{};
    dev->cover.Reset();dev->coverBlur.Reset();
    if (!id || !ctx) return;
    ComPtr<IWICBitmapSource> src = gfx::Decode(bytes->data(), bytes->size(), kCoverPx);
    if (src && SUCCEEDED(ctx->CreateBitmapFromWicBitmap(src.Get(), nullptr, &dev->cover))) {
        dev->coverBlur = gfx::BakeBlur(ctx.Get(), dev->cover.Get(), 6.0f);dev->coverTitle=tr.title;dev->coverMusic=tr.music;
        dev->acceptedCoverId=id;dev->acceptedCoverRecording=recording;
        if(motion&&dev->outgoingCover)dev->coverFadeAt=now;
    }else{dev->outgoingCover.Reset();dev->outgoingTitle.clear();dev->coverTitle.clear();}
}

bool DeskPill::StepBars(float dt, double now) {
    if ((peekRoom && Available().Current() != Quick::Music) || model.reduceMotion || model.coveMotion == 2 || !Has(Model::kDBars) || (!model.contextualIsland&&!model.vizOn)) return false;
    bool playing = model.hasTrack && model.track.playing;
    float l = 0, r = 0;
    if (playing && !model.energySaver) model.Levels(l, r);
    float level = std::sqrt((l + r) / 2); // lifts quiet passages so they stay alive
    bool moving = false;
    for (int i = 0; i < kBarCount; ++i) {
        float wobble = 0.55f + 0.45f * std::sin((float)now * (5.0f + i * 1.7f) + i * 1.3f); // each on its own rhythm
        float want = playing ? anim::Clamp01(level * wobble * 1.4f) : 0;
        bars[i] += (want - bars[i]) * (std::min)(1.0f, dt * 14);
        moving = moving || std::fabs(want - bars[i]) > 0.01f || want > 0.01f;
    }
    return moving;
}

void DeskPill::FitSong(std::vector<Placed>& all, size_t from, size_t to, float room, float gap, float thick) {
    float over = -room, least = kSongLeast * TypeScale(thick);
    for (size_t i = from; i < to; ++i) over += all[i].w + (i > from ? gap : 0);
    for (bool event : {false, true}) // the song gives way first, then the next event
        for (size_t i = to; i-- > from && over > 0;) {
            Placed& p = all[i];
            if (!Stretchy(p.kind) || p.idle || (p.kind == Model::kDNext) != event) continue;
            float cut = (std::min)(over, (std::max)(p.w - least, 0.0f)); // it trims, ending in "..."
            p.w -= cut, over -= cut;
        }
}

int DeskPill::Anchor(const std::vector<int>& items) const { // the chosen item holds the middle; unchosen, the clock does, as it always has
    if (model.contextualIsland && (!spec.split || (!Editing()&&model.IslandMusic()))) return -1; // center live activity, preserve advanced idle anchor
    int mid = spec.mid;
    if (mid == Model::kMidNone) return -1;
    if (mid >= 0 && mid != Model::kDLyrics && In(items, mid)) return mid; // the lyrics only ever borrow the middle
    return In(items, Model::kDClock) ? (int)Model::kDClock : -1;
}

std::vector<DeskPill::Placed> DeskPill::LayOut(const std::vector<int>& items, float len, float thick, float dt) {
    float k = TypeScale(thick), gap = (model.contextualIsland?10.f:kItemGap) * k, inner = len - thick; // the round ends keep their own room
    std::vector<Placed> all;
    int clockAt = -1;
    int anchor = Anchor(items);
    const bool placement=model.contextualIsland&&Editing()&&previewIdle&&spec.split;
    if(inner<=0)return {};
    for (int kind : items) {
        if (kind == Model::kDLyrics && !placement) continue; // live lyrics replace the middle title
        Placed p{kind, 0, 0, L"", 0, false};
        if(placement){p.text=Model::DeskItemName(kind);p.idle=true;}
        else Text(kind, p.text, p.icon, p.idle);
        if (p.idle && !placement) {
            if (!editing || (model.contextualIsland&&!previewIdle)) continue;
            p.text = Model::DeskItemName(kind);
        }
        if (kind == anchor) clockAt = (int)all.size();
        p.w = ItemW(kind, p.text, p.icon, p.idle, thick);
        all.push_back(std::move(p));
    }
    if(model.contextualIsland){
        using M=Model;
        // The selected desktop information stays. Media uses the middle lane, timings
        // stay visible alongside it, and optional widgets yield only when the row is full.
        if(!placement&&In(items,M::kDLyrics)){
            auto media=std::find_if(all.begin(),all.end(),[](const Placed& v){return v.kind==M::kDMusic;});
            int lyricIcon=0;auto words=CurrentLyric();
            // A lyrics-only layout has its own quiet gap indicator, never
            // a forced title/player or a clock the user has deselected.
            if(words.empty()&&media==all.end())words=L"\u266a";
            if(!words.empty()){
                Placed line{M::kDLyrics,0,0,std::move(words),lyricIcon,false};
                line.w=ItemW(line.kind,line.text,line.icon,false,thick);
                if(media!=all.end())*media=std::move(line);else all.push_back(std::move(line));
            }
        }
        auto live=[](int kind){return kind==M::kDLiveTimer||kind==M::kDLiveFocus||kind==M::kDLiveWatch;};
        auto song=[](int kind){return kind==M::kDMusic||kind==M::kDLyrics;};
        auto media=[&](int kind){return song(kind)||kind==M::kDCover||kind==M::kDBars;};
        auto left=[](int kind){return kind==M::kDClock||kind==M::kDDate||kind==M::kWWeather;};
        bool songLane=false;
        mediaLaneMoving=false;
        for(auto& v:all){
            if(placement){v.w=std::max(36.f*k,v.w+12.f*k);continue;}
            if(song(v.kind)){
                // Fixed-size cover/bars share one continuously changing media lane.
                // Ease its demand, not each independent element (which could overlap).
                float wanted=v.kind==M::kDLyrics?canvas->Measure(v.text,Weight::Medium,11.5f*k*model.islandLyricScale/100.f)+8.f*k:cove::islandfit::SongDemand(v.w,k,hot&&!Editing());
                wanted=std::min(800.f,wanted);
                songLane=true;
                const bool glide=dt>0&&!model.InstantMotion()&&!Editing();
                if(!glide||mediaLaneContext!=Ctx()||mediaLaneWidth<0){mediaLaneWidth=wanted;mediaLaneContext=Ctx();}
                else {
                    // Do not shrink the lane under an outgoing line. It glides back
                    // once the complementary fade is complete.
                    if(midFading||(midLastOn&&midLast.kind==M::kDLyrics&&midLast.text!=v.text))
                        wanted=std::max(wanted,mediaLaneWidth);
                    mediaLaneMoving=anim::Approach(mediaLaneWidth,wanted,18.f,dt,.10f);
                }
                v.w=std::min(inner,mediaLaneWidth);
            }
            else if(live(v.kind))v.w=56.f*k;
            else if(v.kind==M::kDClock)v.w=67.f*k;
            else if(v.kind==M::kDDate)v.w=85.f*k;
        }
        if(!songLane){mediaLaneWidth=-1;mediaLaneContext=-1;}
        auto total=[&](){double w=0;for(const auto& v:all)w+=v.w;return w+static_cast<double>(gap)*std::max(0,(int)all.size()-1);};
        auto fitTitle=[&](){for(auto& v:all)if(song(v.kind)){
            // The text may trim temporarily while expanding, but must not evict
            // the selected artwork or visualizer merely because a new line is long.
            const float minimum=std::min(v.w,32.f*k);
            double reserved=static_cast<double>(gap)*std::max(0,(int)all.size()-1);
            for(const auto& other:all)if(&other!=&v)reserved+=other.w;
            v.w=cove::islandfit::TitleWidth(v.w,minimum,inner,reserved);
        }};
        if(placement){
            // Keep every selected widget reachable: compress labels before dropping anything.
            // At high counts the editor's catalog remains the full named inventory.
            gap=std::min(gap,std::max(1.f,inner/(float)std::max<size_t>(1,all.size())*.10f));
            if(total()>inner){
                float free=std::max(1.f,inner-gap*std::max(0,(int)all.size()-1)),sum=0;
                for(const auto& v:all)sum+=v.w;
                if(sum>0)for(auto& v:all)v.w*=free/sum;
            }
        }else fitTitle();
        while(!placement&&cove::islandfit::Overflows(total(),inner)&&all.size()>1){
            auto score=[&](int kind){return kind==M::kDLyrics?110:live(kind)?105:kind==M::kDClock?104:song(kind)?103:kind==M::kDDate?75:kind==M::kDCover?98:kind==M::kDBars?97:kind==M::kWBattery?60:30;};
            auto least=std::min_element(all.begin(),all.end(),[&](const Placed& a,const Placed& b){return score(a.kind)<score(b.kind);});
            all.erase(least);fitTitle();
        }
        if(all.empty())return {};
        // Keep the actual measured lane within the body and retain fixed decorations.
        if(all.size()==1)all.front().w=std::min(all.front().w,std::max(0.f,inner));
        std::vector<Placed> lanes[3];
        bool hasMedia=std::any_of(all.begin(),all.end(),[&](const Placed& v){return media(v.kind);});
        for(auto& v:all){
            int lane=media(v.kind)?1:(live(v.kind)||v.kind==M::kDTimer)?2:v.kind==M::kDClock&&!hasMedia?1:left(v.kind)?0:2;
            // Advanced optional widgets are ordered relative to the configured clock marker.
            // Only clocks/media/timers have fixed roles; all other selections can move across lanes.
            if(spec.split&&!media(v.kind)&&!live(v.kind)&&v.kind!=M::kDClock&&v.kind!=M::kDTimer){
                auto clock=std::find(spec.items.begin(),spec.items.end(),M::kDClock);
                if(clock==spec.items.end())clock=std::find(spec.items.begin(),spec.items.end(),M::kDLayoutPivot);
                auto item=std::find(spec.items.begin(),spec.items.end(),v.kind);
                if(clock!=spec.items.end()&&item!=spec.items.end())lane=item<clock?0:2;
            }
            lanes[lane].push_back(std::move(v));
        }
        if(placement){
            auto rank=[](int kind){return kind==M::kDCover?0:kind==M::kDMusic?1:kind==M::kDLyrics?2:kind==M::kDBars?3:4;};
            std::stable_sort(lanes[1].begin(),lanes[1].end(),[&](const Placed& a,const Placed& b){return rank(a.kind)<rank(b.kind);});
        }
        auto width=[&](const std::vector<Placed>& list){float s=0;for(const auto& v:list)s+=v.w;return s+gap*std::max(0,(int)list.size()-1);};
        float lw=width(lanes[0]),mw=width(lanes[1]),rw=width(lanes[2]);
        float bx=-inner/2,ex=inner/2;
        // Over apps a timing-only pill is content-sized; center its activity row.
        if(!placement&&Ctx()&&lanes[0].empty()&&lanes[1].empty()&&
            !lanes[2].empty()&&std::all_of(lanes[2].begin(),lanes[2].end(),[&](const Placed& v){return live(v.kind);})){
            float x=-rw/2;midAt=-1;
            for(auto& v:lanes[2]){v.x=x;x+=v.w+gap;}
            return lanes[2];
        }
        float low=bx+lw+(lw>0&&mw>0?gap:0),high=ex-rw-mw-(rw>0&&mw>0?gap:0);
        float middle=std::clamp(-mw/2,std::min(low,high),std::max(low,high));
        std::vector<Placed> laidOut;midAt=-1;
        auto place=[&](std::vector<Placed>& lane,float x){for(auto& v:lane){v.x=x;x+=v.w+gap;if(song(v.kind))midAt=(int)laidOut.size();laidOut.push_back(std::move(v));}};
        place(lanes[0],bx);place(lanes[1],middle);place(lanes[2],ex-rw);
        return laidOut;
    }
    Placed sung{Model::kDLyrics, 0, 0, L"", 0, false};
    if (!editing && In(items, Model::kDLyrics)) sung.text = model.DeskItemText(Model::kDLyrics, sung.icon); // the editor shows the middle as it really is
    if (!sung.text.empty()) { // a line is sung: it takes the middle's place until the next gap
        int mid = clockAt >= 0 ? clockAt : (int)all.size() / 2;
        sung.w = ItemW(sung.kind, sung.text, sung.icon, false, thick);
        if (mid < (int)all.size()) all[mid] = std::move(sung);
        else all.push_back(std::move(sung));
        clockAt = mid;
    }
    if (clockAt >= 0 && Stretchy(all[clockAt].kind)) { // the sung line in the middle gives way to what's beside it
        float before = 0, after = 0;
        for (int i = 0; i < (int)all.size(); ++i) {
            if (i == clockAt) continue;
            float w = Stretchy(all[i].kind) ? (std::min)(all[i].w, kSongLeast * k) : all[i].w;
            (i < clockAt ? before : after) += w + gap;
        }
        all[clockAt].w = (std::min)(all[clockAt].w, (std::max)(inner - 2 * (std::max)(before, after), kSongLeast * k));
    }
    std::vector<Placed> out;
    midAt = -1;
    if (clockAt < 0) { // no clock to anchor on: one row, centered
        FitSong(all, 0, all.size(), inner, gap, thick);
        float sum = 0;
        size_t n = 0;
        for (; n < all.size(); ++n) { // what doesn't fit waits at the far end
            float next = sum + (n ? gap : 0) + all[n].w;
            if (next > inner) break;
            sum = next;
        }
        float x = -sum / 2;
        for (size_t i = 0; i < n; ++i) {
            all[i].x = x;
            x += all[i].w + gap;
            out.push_back(all[i]);
        }
        midAt = all.size() / 2 < n ? (int)(all.size() / 2) : -1; // where a sung line would land
        return out;
    }
    all[clockAt].x = -all[clockAt].w / 2;
    float half = inner / 2 - all[clockAt].w / 2 - gap;
    FitSong(all, 0, (size_t)clockAt, half, gap, thick);
    FitSong(all, (size_t)clockAt + 1, all.size(), half, gap, thick);
    float used = 0, x = -inner / 2;
    for (int i = 0; i < clockAt; ++i) { // before the clock, from the pill's start
        used += all[i].w + (i ? gap : 0);
        if (used > half) break;
        all[i].x = x;
        x += all[i].w + gap;
        out.push_back(all[i]);
    }
    midAt = (int)out.size();
    out.push_back(all[clockAt]);
    used = 0;
    x = inner / 2;
    std::vector<Placed> right;
    for (int i = (int)all.size() - 1; i > clockAt; --i) { // after it, from the pill's end
        used += all[i].w + (i == (int)all.size() - 1 ? 0 : gap);
        if (used > half) break;
        x -= all[i].w;
        all[i].x = x;
        x -= gap;
        right.push_back(all[i]);
    }
    out.insert(out.end(), right.rbegin(), right.rend());
    return out;
}

float DeskPill::NeedAll(const std::vector<int>& items) {
    return NeedLen(items, Sh().thick);
}

void DeskPill::Grow(const std::vector<int>& items, float least) {
    // Dormant widgets can wait for room. Never widen a different screen context.
    auto& shape = Sh();
    if(model.contextualIsland) shape.len=std::clamp(shape.len,360.f,800.f);
    else shape.len = (std::max)({shape.len, least, NeedLen(items, shape.thick)});
}

float DeskPill::NeedLen(const std::vector<int>& items, float thick) {
    float gap = kItemGap * TypeScale(thick), left = 0, right = 0, mid = 0;
    bool past = false;
    int anchor = Anchor(items);
    for (int kind : items) {
        if (kind == Model::kDLyrics||kind==Model::kDLayoutPivot) continue; // non-rendered lane pivot
        std::wstring text;
        int ic = 0;
        bool idle = false;
        Text(kind, text, ic, idle);
        if (idle) text = Model::DeskItemName(kind);
        float w = ItemW(kind, text, ic, idle, thick);
        if (Stretchy(kind)) w = (std::min)(w, kSongLeast * TypeScale(thick)); // how long a song's title or a line is never decides how long the pill must be
        if (kind == Model::kDNext) w = kSongLeast * TypeScale(thick); // it's away most of the day: its room is kept, or it'd find none when it comes
        if (kind == anchor) mid = w, past = true;
        else (past ? right : left) += w + gap;
    }
    if (anchor < 0) return left - (left > 0 ? gap : 0) + thick + 2;
    return 2 * (std::max)(left, right) + mid + thick + 2;
}

ComPtr<ID2D1Geometry> DeskPill::BuildBody(float len, float thick, float flat, float curve) const {
    ComPtr<ID2D1PathGeometry> path;
    ComPtr<ID2D1GeometrySink> s;
    if (FAILED(gfx::D2D()->CreatePathGeometry(&path)) || FAILED(path->Open(&s))) return nullptr;
    float xl = -len / 2, xr = len / 2, r = (std::min)(len, thick) * curve / 200;
    if (flat >= 0.5f) { // stuck: square to the edge, shoulders flowing into it, as the island
        float f = (std::min)(kFillet, r) * (flat * 2 - 1);
        s->BeginFigure({xl - f, 0}, D2D1_FIGURE_BEGIN_FILLED);
        s->AddLine({xr + f, 0});
        if (f > 0.01f) s->AddArc({{xr, f}, {f, f}, 0, D2D1_SWEEP_DIRECTION_COUNTER_CLOCKWISE, D2D1_ARC_SIZE_SMALL});
        s->AddLine({xr, thick - r});
        s->AddArc({{xr - r, thick}, {r, r}, 0, D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_SMALL});
        s->AddLine({xl + r, thick});
        s->AddArc({{xl, thick - r}, {r, r}, 0, D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_SMALL});
        s->AddLine({xl, f});
        if (f > 0.01f) s->AddArc({{xl - f, 0}, {f, f}, 0, D2D1_SWEEP_DIRECTION_COUNTER_CLOCKWISE, D2D1_ARC_SIZE_SMALL});
    } else { // floating: round all over; the top corners round out as it leaves the edge
        float tr = (std::max)(r * (1 - flat * 2), 0.01f);
        s->BeginFigure({xl + tr, 0}, D2D1_FIGURE_BEGIN_FILLED);
        s->AddLine({xr - tr, 0});
        s->AddArc({{xr, tr}, {tr, tr}, 0, D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_SMALL});
        s->AddLine({xr, thick - r});
        s->AddArc({{xr - r, thick}, {r, r}, 0, D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_SMALL});
        s->AddLine({xl + r, thick});
        s->AddArc({{xl, thick - r}, {r, r}, 0, D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_SMALL});
        s->AddLine({xl, tr});
        s->AddArc({{xl + tr, 0}, {tr, tr}, 0, D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_SMALL});
    }
    s->EndFigure(D2D1_FIGURE_END_CLOSED);
    s->Close();
    return path;
}

void DeskPill::DrawPill(const Theme& t, const Pose& p, float alpha, float dt) {
    Canvas& c = *canvas;
    D2D1_MATRIX_3X2_F local = Local(p);
    bool kept = p.curve == bodyCurve && std::fabs(p.len - bodyLen) <= 0.01f && std::fabs(p.thick - bodyThick) <= 0.01f && std::fabs(p.flat - bodyFlat) <= 0.001f; // the same shape as last frame: its tessellation is worth keeping
    if (!kept) {
        body = BuildBody(p.len, p.thick, p.flat, p.curve);
        bodyCurve = p.curve;
        bodyLen = p.len, bodyThick = p.thick, bodyFlat = p.flat;
    }
    if (!body) return;
    Color white{1, 1, 1, 1}, black{0.03f, 0.03f, 0.04f, 1};
    Color ink = t.text, dim = t.textDim, lit = t.accentHi;
    int fill = FillNow();
    const auto& track=model.track;
    const bool adaptive=appearance_policy::AdaptiveCover(model.musicAdaptiveTheme!=0,model.settingsThemes,model.HighContrast(),
        model.hasTrack,track.playing,track.cover && !track.cover->empty() && track.palette.has_value(),
        track.coverId,track.palette?track.palette->hue:0.f,track.palette?track.palette->chroma:0.f)!=0;
    if (fill == kFillAccent) ink = dim = lit = theme::Luma(t.accent) > 0.30f ? black : white;
    else if (fill == kFillGlass) ink = dim = lit = theme::TintIsPale(model.GlassTint()) ? black : white;
    else if (fill == kFillClear) ink = dim = lit = white.Mix(black, inkDark);
    c.Target()->SetTransform(local);
    if (fill != kFillClear && p.flat < 0.5f) c.Fill(Rect(-p.len / 2 - 1, 1.5f, p.len + 2, p.thick + 1.5f), p.thick * p.curve / 200 + 1, Color{0, 0, 0, 0.16f * alpha}); // floating: a soft lift off the desktop
    switch (fill) {
    case kFillTheme: {
        Color b = t.bg;
        if(adaptive)b=b.Mix(t.accent,.09f);
        b.a = model.contextualIsland ? 1.f : b.a * model.BgOpacity() / 100.0f;
        c.FillGeometry(body.Get(), b.Alpha(alpha), kept);
        c.StrokeGeo(body.Get(), t.hairTop.Alpha(alpha), 1, kept);
        break;
    }
    case kFillGradient:
        if (model.contextualIsland) {
            Color base=t.bg; base.a=1;
            Color tint=base.Mix(t.accent,.11f); tint.a=1;
            c.FillGeoV(body.Get(), Rect(-p.len/2,0,p.len,p.thick),tint.Alpha(alpha),base.Alpha(alpha),kept);
            c.StrokeGeo(body.Get(),t.hairTop.Alpha(alpha),1,kept);
        } else c.FillGeoV(body.Get(), Rect(-p.len / 2, 0, p.len, p.thick), t.bg.Mix(t.accent, 0.24f).Alpha(alpha), t.bg.Alpha(alpha), kept);
        break;
    case kFillAccent:
        c.FillGeometry(body.Get(), t.accent.Alpha(alpha), kept);
        break;
    case kFillGlass: {
        // In the unified island the compositor samples the actual window behind
        // us. If Windows declines backdrop composition use real tinted
        // translucency rather than displaying an irrelevant wallpaper bitmap.
        if(model.contextualIsland && !studio){
            int tint=model.GlassTint();
            Color tone=tint>=0?Color::Rgb((uint32_t)tint):Color{0.04f,0.04f,0.06f,1};
            if(adaptive)tone=tone.Mix(t.accent,.18f);
            const float shade=1.f-(HostBackdropReady()?glassBlend:0.f)*(theme::TintIsPale(tint)?.70f:.66f);
            c.FillGeometry(body.Get(),tone.Alpha(shade*alpha),kept);
            // Soft directional highlights suggest glass curvature without faking a sampled wallpaper.
            c.FillGeoV(body.Get(),Rect(-p.len/2,0,p.len,p.thick),Color{1,1,1,.13f*alpha},Color{1,1,1,.015f*alpha},kept);
            c.StrokeGeo(body.Get(),Color{1,1,1,.30f*alpha},1.0f,kept);
            if(hostGlass)HostGlassMask(body.Get(),local);
            break;
        }
        if (!wallBlur) {
            c.FillGeometry(body.Get(), wallColor.Alpha(alpha), kept);
        } else {
            c.Target()->SetTransform(D2D1::Matrix3x2F::Translation(-view.x, -view.y));
            ctx->PushLayer(D2D1::LayerParameters1(D2D1::InfiniteRect(), body.Get(), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE, D2D1::Matrix3x2F::Rotation(p.angle) * D2D1::Matrix3x2F::Translation(p.ax, p.ay)), nullptr);
            ctx->DrawBitmap(wallBlur.Get(), WallRect(), alpha, D2D1_INTERPOLATION_MODE_LINEAR);
            ctx->PopLayer();
            c.Target()->SetTransform(local);
        }
        int tint = model.GlassTint();
        c.FillGeometry(body.Get(), tint >= 0 ? Color::Rgb((uint32_t)tint).Alpha((theme::TintIsPale(tint) ? 0.36f : 0.42f) * alpha) : Color{0, 0, 0, 0.30f * alpha}, kept); // the look's tint, as a panel wears it
        c.StrokeGeo(body.Get(), Color{1, 1, 1, 0.26f * alpha}, 1.1f, kept);
        break;
    }
    default:
        break; // clear: the ink, straight on the desktop
    }

    if (!model.contextualIsland && peekRoom && peek.value > 0.f && !Editing()) {
        drawnPose = p;
        placed.clear();
        midFading = false;
        DrawQuick(t, p, alpha * anim::Clamp01((peek.value - (model.contextualIsland?39.f:22.f)) / (model.contextualIsland?27.f:72.f)));
        c.Target()->SetTransform(D2D1::Matrix3x2F::Translation(-view.x, -view.y));
        return;
    }
    float k = TypeScale(p.thick), cy = p.thick / 2, size = 11.5f * k, box = kTextBox * k;
    bool holding = editing && drag != Drag::None;
    SyncItems(); // on the desktop or over an app: its set for there
    if (!editing && input.wheel != 0) { // the wheel over the score: the next game, or the one before; before the layout, so this frame shows it
        D2D1_POINT_2F m = ToLocal(p, input.mouse);
        for (const Placed& it : placed)
            if (it.kind == Model::kDScore && m.x >= it.x - 4 && m.x <= it.x + it.w + 4) {
                model.StepScore(input.wheel > 0 ? -1 : 1);
                relay = true;
                input.wheel = 0;
                break;
            }
    }
    static const std::wstring kNoSong;
    const std::wstring song = model.hasTrack ? PresentedSong() : kNoSong; // a new song shows on the bars' next frame, not at the next second
    if (relay || mediaLaneMoving || editing || leaving || p.len != laidLen || p.thick != laidThick || song != laidSong) {
        laid = LayOut(ContentItems(), p.len, p.thick, dt);
        if(mediaLaneMoving)ui.Wake();
        laidLen = p.len, laidThick = p.thick, laidSong = song;
        if (!editing && !leaving) sig = Shown(); // Watch compares with what's on it now, or a change there and back could be missed
        relay = false;
    }
    placed = laid; // a copy: the glide below moves each x
    drawnPose = p, drawnOnce = true;
    float content = anim::Clamp01((alpha - 0.35f) / 0.65f);

    auto draw = [&](const Placed& it, float a, float dy) {
        float x = it.x, y = cy + dy;
        if (model.contextualIsland && Editing() && previewIdle && spec.split && it.idle) {
            const bool fixed=it.kind==Model::kDClock||it.kind==Model::kDMusic||it.kind==Model::kDLyrics||it.kind==Model::kDCover||it.kind==Model::kDBars||it.kind==Model::kDTimer;
            auto slot=Rect(x+1,y-box*.54f,std::max(1.f,it.w-2),box*1.08f);
            c.Fill(slot,5.f,ink.Alpha(fixed?.13f:.22f));
            c.Stroke(slot,5.f,ink.Alpha(.45f),.75f);
            const float grip=(!fixed&&Width(slot)>=42)?9.f:0.f;
            if(grip>0)for(int n=0;n<3;++n)c.Dot({slot.left+5,y-3+n*3.f},1.f,ink.Alpha(.8f));
            c.Text(it.text,Rect(slot.left+2+grip,slot.top,std::max(1.f,Width(slot)-4-grip),Height(slot)),Weight::Medium,std::min(size,11.f*k),ink.Alpha(.95f),Align::Center);
            return;
        }
        if (it.kind == Model::kDMark) {
            if (it.icon != glyph::Sparkle) {
                D2D1_POINT_2F center{x + it.w / 2, y};
                c.Icon(it.icon, center, 13 * k, lit.Alpha(a));
                c.Arc(center, 10 * k, -1.5708f, 6.28f, lit.Alpha(.24f * a), 1.6f);
                float progress = anim::Clamp01(model.ActivityFrac());
                if (progress > .001f) c.Arc(center, 10 * k, -1.5708f, progress * 6.28f, lit.Alpha(a), 1.6f);
                return;
            }
            for (int i = 0; i < 24; ++i) {
                auto at = [&](int j) { return D2D1_POINT_2F{x + j * it.w / 24, y + 2.6f * k * std::cos(j * .5235988f)}; };
                c.Line(at(i), at(i + 1), lit.Alpha(a), 2.5f * k);
            }
            return;
        }
        if (!it.idle && it.kind == Model::kDCover) { // the song's art, rounded like an app icon
            float art = p.thick - kArtInset;
            D2D1_RECT_F r = Rect(x, y - art / 2, art, art);
            const bool fading=dev&&dev->cover&&dev->outgoingCover&&dev->coverFadeAt;
            const float blend=fading?anim::SoftStep(anim::Clamp01((float)(GetTickCount64()-dev->coverFadeAt)/180.f)):1.f;
            if (dev && dev->cover){
                if(fading){c.Art(dev->outgoingCover.Get(),nullptr,r,art*.24f,a);ui.Wake();}
                c.Art(dev->cover.Get(),dev->coverBlur.Get(),r,art*.24f,a*blend);
            }else if(dev&&dev->coverGap.Carry(GetTickCount64())&&dev->outgoingCover){
                c.Art(dev->outgoingCover.Get(),nullptr,r,art*.24f,a);
            }
            else c.Fill(r, art * 0.24f, ink.Alpha(0.14f * a)), c.Icon(glyph::Music, {x + art / 2, y}, art * 0.6f, lit.Alpha(a), true);
            return;
        }
        if (!it.idle && it.kind == Model::kDBars) {
            for (int i = 0; i < kBarCount; ++i) {
                float bh = (kBarLow + kBarRise * bars[i]) * k, bw = kBarW * k;
                c.Fill(Rect(x + i * kBarStep * k, y - bh / 2, bw, bh), bw / 2, lit.Alpha(a));
            }
            return;
        }
        float tx = x;
        if (it.icon) {
            float is = 15 * k;
            if (it.kind == Model::kDRecord) { // a steady dot: red while recording, faint while paused, waiting or refused. still, so it costs no frames
                bool on = model.clip.Now() == ClipKeeper::kRecording;
                c.Dot({x + is / 2, y}, kRecDot * k, (on ? kRecRed : lit.Alpha(0.45f)).Alpha(a));
            } else {
                c.Icon(it.icon, {x + is / 2, y}, is, lit.Alpha(a), true);
            }
            tx += is + 5 * k;
        }
        if(it.kind==Model::kWWeather&&!it.idle&&!it.text.empty()){
            const float room=(std::max)(0.f,x+it.w-tx);
            c.Text(it.text,Rect(tx,y-12*k,room,13*k),Weight::Medium,10.5f*k,ink.Alpha(a));
            const auto source=Rect(tx,y+1*k,room,12*k);
            c.Text(weather_credit::kLabel,source,Weight::Medium,9.5f*k,ink.Alpha(a*.84f));
            // Keep attribution neutral in the compact layout.
            return;
        }
        float textSize=it.kind==Model::kDLyrics?size*model.islandLyricScale/100.f:size;
        float room=std::max(0.f,x+it.w-tx+(it.kind==Model::kDLyrics?-2.f:2.f));
        if(it.kind==Model::kDLyrics&&model.contextualIsland&&!Editing()&&room>0){
            // Constant optical size during the animation. Shrink only once for
            // truly extreme lines, against the fixed maximum supported lane.
            const float wanted=canvas->Measure(it.text,Weight::Medium,textSize);
            const float maxRoom=std::max(1.f,std::min(spec.edge?MH:MW,800.f)-p.thick-72.f*k);
            if(wanted>maxRoom&&wanted>0)textSize=std::max(textSize*.75f,std::floor(textSize*maxRoom/wanted*2.f)*.5f);
            textSize=std::max(8.f,std::floor(textSize*2.f)*.5f);
            room=std::floor(room); // bounded layout-cache keys; never extend beyond actual lane
        }
        const float textBox=it.kind==Model::kDLyrics?std::min(p.thick-2,std::max(box,textSize*1.65f)):box;
        if (!it.text.empty()&&room>0){
            const auto rect=Rect(tx,y-textBox/2,room,textBox);
            const auto color=it.kind==Model::kDClock||it.kind==Model::kDScore||it.kind==Model::kDLyrics?ink:model.contextualIsland?ink.Mix(dim,.35f):dim;
            const bool fading=it.kind==Model::kDMusic&&dev&&dev->cover&&dev->outgoingCover&&dev->coverFadeAt&&!dev->outgoingTitle.empty();
            const float blend=fading?anim::SoftStep(anim::Clamp01((float)(GetTickCount64()-dev->coverFadeAt)/180.f)):1.f;
            if(fading){
                const auto old=cove::tracktitle::Display(dev->outgoingTitle,dev->outgoingMusic);
                if(old!=it.text)c.Text(old,rect,Weight::Medium,textSize,color.Alpha(a*(1-blend)),Align::Left,&dev->outgoingTitle);
                else {c.Text(it.text,rect,Weight::Medium,textSize,color.Alpha(a),Align::Left,&model.track.title);return;}
            }
            const std::wstring* raw=it.kind==Model::kDMusic&&!it.idle?&PresentedRawSong():nullptr;
            c.Text(it.text,rect,Weight::Medium,textSize,color.Alpha(a*blend),Align::Left,raw);
        }
    };
    std::wstring key; // the middle: a line coming, changing or going crossfades instead of snapping
    if (midAt >= 0) key = placed[midAt].kind == Model::kDLyrics ? L"L" + placed[midAt].text : L"K" + std::to_wstring(placed[midAt].kind);
    double now = Seconds();
    const bool single=model.contextualIsland&&!Editing();
    cove::LyricHandoff::Sample lineSample;
    const auto oldKey=midKey;
    midVisibleDraws=0;midVisibleText.clear();midVisibleAlpha=0;
    if(single) {
        const std::wstring recording=model.track.title+L"\n"+model.track.artist+L"\n"+model.track.album;
        const bool reset=midRecording!=recording||midRecordingId!=model.track.recordingId||midContext!=Ctx();
        const bool lyric=(!key.empty()&&key[0]==L'L')||(!oldKey.empty()&&oldKey[0]==L'L')||
                         (midLastOn&&midLast.kind==Model::kDLyrics);
        const bool immediate=reset||model.InstantMotion()||!model.hasTrack||!model.track.playing||!lyric||midAt<0;
        if(reset){midHandoff.Reset();midLastOn=false;}
        midRecording=recording;midRecordingId=model.track.recordingId;midContext=Ctx();
        const bool was=midFading;
        lineSample=midHandoff.Step(key,now,immediate);
        midFading=lineSample.moving;
        if(midFading||was){ui.Wake();if(was&&!midFading)relay=true;}
        midKey=key;
    } else {
        midHandoff.Reset();midContext=-1;
    }
    if (!single && key != midKey) {
        bool sung = (!key.empty() && key[0] == L'L') || (!midKey.empty() && midKey[0] == L'L');
        midFading = sung && !editing && !model.InstantMotion() && (!model.contextualIsland||midLastOn);
        if (midFading) midSince = now, midWas = midLast, midHad = midLastOn;
        midKey = key;
    }
    float u = 1; // how far through the fade
    if (!single && midFading) {
        ui.Wake(); // not ambient visualizer cadence while transitioning words
        u = (float)((now - midSince) / (model.contextualIsland?.20:kMidFade));
        if (u >= 1) {midFading = false;u=1;if(model.contextualIsland){relay=true;ui.Wake();}}
    }
    auto soft = [](float v) { v = anim::Clamp01(v); return v * v * (3 - 2 * v); };
    float glide = 1 - (1 - u) * (1 - u) * (1 - u); // fast off the mark, settling slowly
    float e = model.contextualIsland?soft(u):soft((u - kMidIn) / (1 - kMidIn)), gone = model.contextualIsland?e:soft(u / kMidOut); // the new one's in, the old one's out
    float rise = model.contextualIsland || model.InstantMotion() || model.coveTransition==0 ? 0 : kMidRise * k;
    const bool clipContent=model.contextualIsland&&!Editing();
    if(clipContent)c.PushClip(Rect(-p.len/2+p.thick/2,1,std::max(0.f,p.len-p.thick),std::max(0.f,p.thick-2)));
    for (int i = 0; i < (int)placed.size(); ++i) {
        Placed& it = placed[i];
        bool mid = i == midAt && midFading;
        const uint32_t motionId=Ui::Id("dk.x",it.kind);
        bool instant=model.InstantMotion()||(model.contextualIsland&&!Editing())||(Editing()&&previewIdle&&spec.split&&!holding);
        if(instant)ui.Snap(motionId,it.x);
        float eased=instant?it.x:ui.Smooth(motionId,it.x,holding?22.f:16.f); // neighbours slide aside, they don't jump
        if (!mid) it.x = eased; // a new line rises in where it belongs, not sideways from where the last one sat
        if (drag == Drag::Item && it.kind == dragKind && moved) continue; // its place stays open under the mouse
        float a = content * (it.idle ? 0.45f : 1.0f);
        if(single && i==midAt) {
            auto visible=it;
            // Reuse the actually painted outgoing content in the current lane,
            // so the cover and bars retain their continuous geometry.
            if(lineSample.key!=key && midLastOn){
                visible=midLast;visible.x=it.x;visible.w=it.w;
            }
            const float opacity=a*lineSample.alpha;
            if(opacity>0.f && !lineSample.key.empty()){
                draw(visible,opacity,0);
                ++midVisibleDraws;midVisibleText=visible.text;midVisibleAlpha=opacity;
            }
            if(lineSample.key==key){midLast=it;midLastOn=true;}
        }else draw(it, mid ? a * e : a, mid ? rise * (1 - glide) : 0);
    }
    if (!single && midFading && midHad) {
        // The outgoing line used to retain the previous (larger) lane when the
        // body contracted, which could overpaint the edge and other widgets.
        if(model.contextualIsland){
            if(midAt>=0){auto previous=midWas;previous.x=placed[midAt].x;previous.w=placed[midAt].w;draw(previous,content*(1-gone),0);}
        }else draw(midWas,content*(1-gone),-rise*glide);
    }
    if(clipContent)c.PopClip();
    if(!single){midLastOn=midAt>=0;if(midLastOn)midLast=placed[midAt];}
    else if(midAt<0)midLastOn=false;
    c.Target()->SetTransform(D2D1::Matrix3x2F::Translation(-view.x, -view.y));
}

void DeskPill::CompactDropHover(bool active) {
    if(active){compactDropAt=0;dropLocalGoal=0;}
    if(compactDropHover==active)return;
    compactDropHover=active; Poke();
}
void DeskPill::CompactDropPosition(POINTL pt){
    if(!compactDropHover||!hwnd)return;
    POINT point{pt.x,pt.y};ScreenToClient(hwnd,&point);
    const auto local=ToLocal(drawnPose,{point.x/scale+windowView.x,point.y/scale+windowView.y});
    const float next=std::clamp(local.x,-drawnPose.len*.28f,drawnPose.len*.28f);
    if(std::fabs(next-dropLocalGoal)>.5f){dropLocalGoal=next;Poke();}
}
bool DeskPill::CompactDropDone(IDataObject* data,const sys::Shelf::DragContext& context) {
    if(!CompactDropReady())return false;
    compactDropAccepted=model.shelf.Add(data,context);
    compactDropHover=false;
    compactDropAt=GetTickCount64();
    Poke();
    return compactDropAccepted;
}

void DeskPill::OpenPrimary() {
    if (!onOpen) return;
    // Ordinary island entry is resolved by Drawer::Open using the saved
    // Initial tab. Explicit activity or drag requests set their own page.
    onOpen();
}

void DeskPill::OpenClick() {
    if (model.contextualIsland || !model.islandDouble || !SetTimer(hwnd, 5, GetDoubleClickTime(), nullptr)) OpenPrimary();
}

void DeskPill::Want(bool up, HMONITOR on, bool immediate) {
    if (Editing()) return;
    if (!up && immediate) {
        if (!wantUp && (!hwnd || !IsWindowVisible(hwnd))) return;
        wantUp = false;
        revealAfterFrame = false;
        ClearQuick();
        input = {};
        if (hwnd && GetCapture() == hwnd) ReleaseCapture();
        appear = {};
        compactDropHover=false;compactDropAt=0;dropGlow=dropLocal=dropLocalGoal=0;rightPressed=false;
        if (hwnd) ShowWindow(hwnd, SW_HIDE);
        FreeDev();
        if (hwnd) KillTimer(hwnd, kTrimTimer);
        trimArmed = trimDue = false;
        dirty = false;
        lastFrame = 0;
        return; // the next owner never draws simultaneously
    }
    if (up == wantUp && (!up || on == screen)) return;
    wantUp = up;
    if (!hwnd) return;
    ClearQuick();
    if (up) {
        Measure(on);
        shapeShift = false;
        rest = Goal();
        FitWindow();
        if(model.contextualIsland){lastRegion[0].x=LONG_MIN;HRGN rg=CreateRectRgn(0,0,0,0);if(rg&&!SetWindowRgn(hwnd,rg,FALSE))DeleteObject(rg);}
        if (!revealAfterFrame) ShowWindow(hwnd, SW_SHOWNOACTIVATE);
        model.WantDeskAudio();
        SampleInk();
        inkDark = inkGoal;
    }
    appear.target = up ? 100.0f : 0.0f;
    appear.damp = model.reduceMotion||model.coveMotion==2 ? 1.0f : model.contextualIsland ? .94f : up ? 0.62f : 0.92f;
    cursor = IDC_HAND;
    Poke();
}

void DeskPill::Second() {
    if ((studio && editing) || peek.target > 0) Poke(); // the clocks in it tick
    if (!wantUp || Editing()) return;
    if((model.contextualIsland&&spec.edge!=model.Edge()) || model.monitorPlacement!=placementEnabledNow || model.monitorPlacementVersion!=placementVersionNow)
        OnDisplayChange(screen); // one rebuild on a placement change, not on every update
    if (Has(Model::kWWeather)) model.Prefetch();
    if (Has(Model::kDBatTime)) model.ReadBattery(); // a no-op while the forecast is fresh
    if (Has(Model::kDVolume)) model.ReadAudio();
    if (Has(Model::kDBtBattery)) model.PollBtCharges(); // a minute apart, off the ui thread
    constexpr int kInkEvery = 2; // seconds: a page scrolls, a slideshow moves on; a thin band is a cheap read
    if (FillNow() == kFillClear && ++inkTick >= kInkEvery) inkTick = 0, SampleInk();
    if (!dirty && !model.energySaver && Has(Model::kDBars) && (model.contextualIsland||model.vizOn) && model.hasTrack && model.track.playing) { // a silence let the bars rest: is the sound back
        float l = 0, r = 0;
        model.Levels(l, r);
        if (std::sqrt((l + r) / 2) > kBarsWake) dirty = true; // the bars alone: nothing to lay out again
    }
    Watch();
}

std::wstring DeskPill::Shown() const {
    std::wstring now = std::to_wstring(model.hasTrack ? model.track.coverId : 0) + (model.hasTrack && model.track.playing ? L"p|" : L"|");
    if(model.hasTrack&&Has(Model::kDMusic))now+=std::to_wstring(model.track.recordingId)+L"|"+PresentedRawSong()+L"|";
    now += std::to_wstring(model.contextualIsland) + L"|" + std::to_wstring(model.IslandActivity()) + L"|" + std::to_wstring(model.IslandMusicFor(onApp)) + L"|" + std::to_wstring(model.islandLyricScale) + L"|" + std::to_wstring(model.showArt) + L"|" + std::to_wstring(model.vizOn) + L"|"; // a new song's art; the bars start and stop
    if (model.contextualIsland && model.activityBubble) {
        if(model.timerOn) now+=L"T"+model.ActivityText(Model::kActTimer)+(model.timerPaused?L"p":L"");
        if(model.focusOn) now+=L"F"+model.ActivityText(Model::kActFocus)+(model.focusPaused?L"p":L"")+(model.focusBreak?L"b":L"");
        if(model.swOn||model.swAccum) now+=L"W"+model.ActivityText(Model::kActWatch)+(model.swOn?L"":L"p");
    }
    if (model.activityBubble && Has(Model::kDMark) && model.Activity() != Model::kActNone)
        now += std::to_wstring((int)(model.ActivityFrac() * 360)) + L"|";
    for (int kind : ContentItems()) {
        std::wstring text;
        int ic = 0;
        bool idle = false;
        if(kind==Model::kDLyrics&&model.contextualIsland)text=CurrentLyric();
        else Text(kind, text, ic, idle); // as it's drawn, the sung line too
        now += text + L"|" + std::to_wstring(ic) + L"|";
    }
    return now;
}

void DeskPill::Watch() {
    std::wstring now = Shown();
    if (now != sig) {
        sig = std::move(now); relay = true;
        if(model.contextualIsland && wantUp && !Editing() && !shapeShift && std::fabs(rest.len-Goal().len)>1){shapeShift=true;FitWindow();}
        Poke();
    }
    double wait = Has(Model::kDLyrics) ? model.LyricWait() : -1;
    KillTimer(hwnd,kLyricTimer);
    if (wait >= 0 && wait < kLyricSoon) SetTimer(hwnd, kLyricTimer, (UINT)(wait * 1000) + kLyricLateMs, nullptr); // a new line lands between the seconds
}

void DeskPill::Frame(const Theme& shell) {
    // Sample exactly once before geometry, layout and paint. A line boundary
    // cannot make the width belong to one line and the text to another.
    struct FrameGuard {bool& active;~FrameGuard(){active=false;}} guard{samplingLyric};
    if(model.contextualIsland&&!Editing()&&model.PillLyrics()){
        samplingLyric=false;frameLyric=CurrentLyric();samplingLyric=true;
        if(frameLyric!=previousFrameLyric){previousFrameLyric=frameLyric;relay=true;}
    }
    double now = Seconds();
    if(!wantUp||Editing()||aside)shelfCaptureCueAt=0; // no delayed cue on a newly revealed owner
    if(entryPending&&entrySubmitted){
        if(!EntryCommitReady()){dirty=false;return;}
        // Commit acknowledgement, not an elapsed timer, starts editor motion.
        // Keep the previous region/source owner until the first real frame is ready.
        DwmFlush();
        entryPending=entrySubmitted=false;
        if(!studio){
            ShapeRegion(drawnPose);
            if(revealAfterFrame){revealAfterFrame=false;ShowWindow(hwnd,SW_SHOWNOACTIVATE);}
            if(onEditReady)onEditReady();
        }else{
            // The full-screen studio's first committed frame can be
            // transparent. Keep its previous owner and click region until a
            // visible studio frame has actually presented.
            if(revealAfterFrame){revealAfterFrame=false;ShowWindow(hwnd,SW_SHOWNOACTIVATE);}
        }
        lastFrame=now;
    }
    float dt = lastFrame > 0 ? (float)(std::min)(now - lastFrame, 0.05) : 1 / 60.0f;
    lastFrame = now;
    // The first frame after an idle lyric gap must not advance an entire
    // 50ms catch-up at once. Rate-limit geometry even if a frame was late,
    // then keep lyrics at the full present cadence during their fade.
    const float lyricDt=samplingLyric&&!model.InstantMotion()?std::min(dt,1.f/40.f):dt;
    if (!editing && !leaving && !doneAfterPresent && !studioDoneAfterPresent && appear.target <= 0 && appear.value <= 0.5f) { // gone: the window and its memory too
        appear = anim::Spring{};
        ShowWindow(hwnd, SW_HIDE);
        FreeDev();
        KillTimer(hwnd, kTrimTimer);
        trimArmed = trimDue = false;
        dirty = false;
        lastFrame = 0;
        if (onTidy) onTidy(); // the panel may be dropping in its place: the drawer knows if this is the moment
        return;
    }
    bool tidy = trimDue && !editing && !leaving, renewed = false; // resting a while: the tidy-up rides this frame
    trimDue = false;
    if (tidy && devWide) renewed = RenewDev();
    if (!EnsureDev()) {
        dirty = doneAfterPresent||studioDoneAfterPresent||entryPending;
        return;
    }
    bool moving = (editing || leaving) && !entryPending && StepEdit(dt);
    if (leaving && intro <= 0.01f && (!(model.contextualIsland&&!studio)||!moving)) { // before the frame opens, Leave can drop the buffers; then on to a real frame: the wait that brought us here is only paid back by a present
        Leave();
        relay = true; // the editor's layout goes with it
        moving = true;
        if (!EnsureDev()) {
            dirty = doneAfterPresent||studioDoneAfterPresent||entryPending;
            return;
        }
    }
    bool arranging = editing || leaving;
    if (!arranging) {
        if(model.reduceMotion||model.coveMotion==2)appear.value=appear.target,appear.vel=0;
        moving = (model.contextualIsland ? appear.StepBounded(dt) : appear.Step(dt)) || moving;
        moving = StepRest(lyricDt) || moving;
        moving = StepQuick(dt) || moving;
        if (!EnsureDev()) { // settling can drop the buffers
            dirty = doneAfterPresent||studioDoneAfterPresent||entryPending;
            return;
        }
    }
    if ((FillNow()==kFillGlass && !model.contextualIsland) || (studio && editing)) LoadWall(studio && editing);
    moving = anim::Approach(inkDark, inkGoal, 8, dt, 0.004f) || moving;
    SyncCover();
    if(dev->coverFadeAt)moving=true; // bounded single presentation transition
    bool barsMoving = StepBars(dt, now);
    const bool backdropBefore=HostBackdropReady();
    if(!hostGlassWanted||!backdropBefore)glassBlend=0.f;
    else if(model.InstantMotion()||model.HighContrast())glassBlend=1.f;
    else moving=anim::Approach(glassBlend,1.f,18.f,dt,.004f)||moving;
    canvas->NewFrame();
    access.Enable(model.a11yReader!=0);
    const bool hear=access.Listening();
    canvas->Listen(hear);ui.Listen(hear);
    ctx->BeginDraw();
    ctx->SetTransform(D2D1::Matrix3x2F::Identity());
    ctx->Clear(D2D1::ColorF(0, 0, 0, 0));
    ui.Begin(*canvas, (entryPending||studioOpening||(leaving&&model.contextualIsland))?Input{}:input, dt, now,model.InstantMotion());
    ctx->SetTransform(D2D1::Matrix3x2F::Translation(-view.x, -view.y));
    bool useEditorRegion=false,releaseEditorRegion=false;
    D2D1_RECT_F editorBody{},editorTools{};
    if (arranging) {
        if (studio) DrawBackdrop();
        if (studio) {
            const bool blocked=ui.Blocked();
            if(entryPending||studioOpening||leaving)ui.Block(true);
            DrawStudio(shell);
            ui.Block(blocked);
        } else if(entryPending){
            // The first editor-sized frame is the saved live presentation,
            // at the already visible pose. No controls or draft content yet.
            const bool idle=previewIdle;
            editing=false;previewIdle=false;
            DrawPill(shell,pose,1,0);
            editing=true;previewIdle=idle;
            SyncItems();relay=true;
        } else {
            DrawGuides(shell);
            DrawPill(shell, pose, 1);
            if (editing || (leaving&&model.contextualIsland)) {
                const bool fadeControls=model.contextualIsland;
                const bool fadingOut=fadeControls&&leaving;
                if(fadingOut)ui.Block(true);
                if(fadeControls)ctx->PushLayer(D2D1::LayerParameters1(D2D1::InfiniteRect(),nullptr,D2D1_ANTIALIAS_MODE_PER_PRIMITIVE,D2D1::IdentityMatrix(),anim::SoftStep(intro)),nullptr);
                DrawGrips(shell);
                // During the fade the controls retain their final draft values,
                // while the actual island already follows the saved live profile.
                D2D1_RECT_F bar{};
                if(fadingOut){
                    std::swap(spec,exitSpec);
                    std::swap(itemsCtx,exitItemsCtx);
                    std::swap(previewApps,exitPreviewApps);
                    std::swap(previewIdle,exitPreviewIdle);
                    DrawBar(shell);
                    bar=BarRect();
                    std::swap(previewIdle,exitPreviewIdle);
                    std::swap(previewApps,exitPreviewApps);
                    std::swap(itemsCtx,exitItemsCtx);
                    std::swap(spec,exitSpec);
                }else{
                    DrawBar(shell);
                    bar=BarRect();
                    ui.DrawFocus(shell.accentHi,shell.bg);
                    if (editing && input.pressed && !pressedOnBar) PressPill();
                    if (editing && drag != Drag::None) DragNow();
                    if (editing) DrawFloater(shell);
                    if (editing && input.released) Land();
                }
                if(fadeControls)ctx->PopLayer();
                if(fadingOut)ui.Block(false);
                // A full-screen editor buffer is never a full-screen mouse
                // target. Keep both the moving body and fading controls visible.
                if ((editing||fadingOut) && drag == Drag::None && !input.down) {
                    useEditorRegion=true;editorBody=Box(pose,24);editorTools=Inset(bar,-3,-4);
                } else if (editing && input.down && drag != Drag::None) {
                    releaseEditorRegion=true;
                }
            }
        }
    } else {
        float s = appear.value / 100, a = anim::Clamp01(s); // grows from a short bead, sliding out from its edge; a touch past full on the bounce
        Pose p = QuickPose(rest, anim::Clamp01(peek.value / 100));
        p.len = p.len * (0.45f + 0.55f * s);
        float back = (1 - s) * (p.thick + (Sh().floats ? Sh().gap : 0) + 6);
        p.ax += spec.edge == 1 ? -back : spec.edge == 2 ? back : 0;
        p.ay += spec.edge == 0 ? -back : 0;
        DrawPill(shell, p, a, lyricDt);
        // Apply the new native region only after the matching frame presents.
        const bool stillDrop=model.reduceMotion||model.coveMotion==2||model.HighContrast();
        const float dropGoal=compactDropHover||compactDropAt?1.f:0.f;
        if(stillDrop){dropGlow=dropGoal;dropLocal=0;}
        else {
            moving=anim::Approach(dropGlow,dropGoal,28.f,dt,.01f)||moving;
            moving=anim::Approach(dropLocal,compactDropHover?dropLocalGoal:0.f,21.f,dt,.15f)||moving;
        }
        const auto capturePhase=sys::shelfcue::Sample(shelfCaptureCueAt,GetTickCount64(),stillDrop);
        if(capturePhase.visible&&!compactDropHover&&!compactDropAt&&dropGlow<=.01f){
            ctx->SetTransform(Local(p));
            DrawShelfCaptureCue(*canvas,shell,{0,p.thick/2},p.len-12,p.thick,capturePhase);
            ctx->SetTransform(D2D1::Matrix3x2F::Translation(-view.x,-view.y));
            moving=moving||capturePhase.animate;
        }
        if (compactDropHover || compactDropAt || dropGlow>.01f) {
            const float elapsed=compactDropAt?static_cast<float>(GetTickCount64()-compactDropAt):0.f;
            if(compactDropAt&&!compactDropHover&&elapsed>=480.f)compactDropAt=0, moving=true;
            else{
                const bool still=model.reduceMotion||model.coveMotion==2||model.HighContrast();
                const float u=std::clamp(elapsed/480.f,0.f,1.f);
                ctx->SetTransform(Local(p));
                const float r=std::min(p.thick*.43f,16.f);
                const float swell=still?1.f:1.f+.10f*std::sin(u*6.2831853f);
                const D2D1_POINT_2F center{dropLocal,p.thick/2};
                canvas->Dot(center,r*swell,shell.accent.Alpha(dropGlow));
                canvas->Icon(compactDropHover||!compactDropAt?glyph::Drop:compactDropAccepted?glyph::Check:glyph::Close,center,r*1.16f,shell.onAccent.Alpha(dropGlow));
                if(!still&&!compactDropHover&&compactDropAccepted&&compactDropAt)
                    canvas->Ring(center,r+(1-u)*5.f,shell.accentHi.Alpha((1-u)*.6f),1.2f);
                ctx->SetTransform(D2D1::Matrix3x2F::Translation(-view.x,-view.y));
                moving=moving||compactDropAt!=0;
            }
        }
    }
    if (editing && drag == Drag::None && ui.Hand()) cursor = IDC_HAND;
    ui.End();
    ctx->SetTransform(D2D1::Matrix3x2F::Identity());
    HRESULT hr = ctx->EndDraw();
    if(hear&&SUCCEEDED(hr))access.Publish(ui,*canvas,scale,{windowView.x-view.x,windowView.y-view.y},editing);
    bool busy = ui.Busy();
    input.pressed = input.released = input.rclick = false;
    input.wheel = 0;
    if (FAILED(hr)) {
        if (hr==D2DERR_RECREATE_TARGET && dev && devGen == dev->gen) {
            dev->Reset();
            dev->gen++;
        }
        FreeDev();
        dirty = true;
        return;
    }
    if(entryPending&&entryPixelCheck&&verification::Active()){
        const auto local=Local(drawnPose);
        const auto& transform=*D2D1::Matrix3x2F::ReinterpretBaseType(&local);
        const auto center=transform.TransformPoint({0.f,drawnPose.thick*.5f});
        entryPixelAlpha=center.x>=0&&center.y>=0?EntryPixelAlpha(dev->d3d.Get(),swap.Get(),
            static_cast<UINT>(center.x*scale),static_cast<UINT>(center.y*scale)):-1;
    }
    bool calm = !moving && !busy && !midFading && drag == Drag::None; // only the little bars are moving: a fraction of the frames
    const double submitStart=verification::perf?Seconds():0;
    hr = swap->Present(calm && barsMoving ? kBarsSync : 1, 0);
    if(verification::perf&&SUCCEEDED(hr)){
        verification::pillSubmitMs=(Seconds()-submitStart)*1000;
        ++verification::pillFrames;
        if(verification::WarmMeasured()){
            ++verification::warmPillFrames;
            if(moving||busy||midFading||drag!=Drag::None)++verification::warmPillMoving;
            else if(barsMoving)++verification::warmPillBars;
            else ++verification::warmPillStill;
        }
    }
    if (hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET) {
        if (dev && devGen == dev->gen) {
            dev->Reset();
            dev->gen++;
        }
        FreeDev();
        dirty = true;
        return;
    }
    if(swapPending&&SUCCEEDED(hr)){
        bool installed=hostGlass?HostSwapPresented():visual&&SUCCEEDED(visual->SetContent(swap.Get()))&&SUCCEEDED(visual->SetOffsetX((view.x-windowView.x)*scale))&&SUCCEEDED(visual->SetOffsetY((view.y-windowView.y)*scale))&&SUCCEEDED(dev->dcomp->Commit());
        if(!installed){if(hostGlass)hostGlassRejected=true;FreeDev();dirty=true;return;}
        swapPending=false;moving=true; // backdrop mask/tint can settle on the next complete frame
    }
    if(!hostGlassWanted&&SUCCEEDED(hr))HostBackdrop(false);
    moving=moving||(backdropBefore!=HostBackdropReady());
    if(SUCCEEDED(hr)){
        if(useEditorRegion){
            auto region=[&](D2D1_RECT_F r,float radius){
                return CreateRoundRectRgn((int)std::floor((r.left-windowView.x)*scale),(int)std::floor((r.top-windowView.y)*scale),
                    (int)std::ceil((r.right-windowView.x)*scale)+1,(int)std::ceil((r.bottom-windowView.y)*scale)+1,
                    (int)(radius*2*scale),(int)(radius*2*scale));
            };
            HRGN handles=region(editorBody,12),tools=region(editorTools,20);
            if(handles&&tools&&CombineRgn(handles,handles,tools,RGN_OR)!=ERROR){
                HRGN current=CreateRectRgn(0,0,0,0);
                const bool same=current&&GetWindowRgn(hwnd,current)!=ERROR&&EqualRgn(current,handles);
                if(current)DeleteObject(current);
                if(!same&&SetWindowRgn(hwnd,handles,FALSE)){
                    handles=nullptr;
                    lastRegion[0].x=LONG_MIN; // editor shape is not the cached compact polygon
                }
            }
            if(handles)DeleteObject(handles);
            if(tools)DeleteObject(tools);
        }else if(releaseEditorRegion){
            RECT bounds{};
            if(GetWindowRgnBox(hwnd,&bounds)!=ERROR&&SetWindowRgn(hwnd,nullptr,FALSE))
                lastRegion[0].x=LONG_MIN;
        }
    }
    if(!arranging&&!aside&&wantUp&&SUCCEEDED(hr))ShapeRegion(drawnPose);
    if (revealAfterFrame && !entryPending && SUCCEEDED(hr)) {
        // The old compact/fullscreen backbuffer must never be displayed at
        // the new window origin. Show only after presenting the new geometry.
        revealAfterFrame = false;
        ShowWindow(hwnd, SW_SHOWNOACTIVATE);
    }
    if (renewed) { // the new device's first frame is in: now it shows, and the old one is gone for good
        devWide = false;
    }
    if (tidy) {
        gfx::Settle(dev->d3d.Get());
        if (onTidy) onTidy(); // idle pages and freed heap back to windows; what the bars touch comes right back
    }
    if(finishRequest>=0&&editing&&!entryPending&&SUCCEEDED(hr)){const bool save=finishRequest!=0;Finish(save);moving=true;}
    bool resting = !arranging && !moving && !busy && drag == Drag::None && appear.target > 0;
    if (!resting) trimArmed = false; // something moved: tidied again once it settles
    else if (!trimArmed) trimArmed = true, SetTimer(hwnd, kTrimTimer, kTrimMs, nullptr);
    if (inkDue > 0 && now >= inkDue) inkDue = 0, SampleInk();
    if(studioOpening&&!entryPending&&SUCCEEDED(hr)&&!swapPending&&intro>=.25f){
        studioOpening=false;
        if(SetWindowRgn(hwnd,nullptr,FALSE))lastRegion[0].x=LONG_MIN; // only once there is a visible studio
        if(onEditReady)onEditReady();
        ShowWindow(hwnd,SW_SHOW);
    }
    if(studioDoneAfterPresent&&SUCCEEDED(hr)&&!swapPending){
        studioDoneAfterPresent=false;
        studioOpening=false;
        ShowWindow(hwnd,SW_HIDE); // transparent studio no longer owns input
        if(onStudioDone)onStudioDone();
    }
    if(entryPending&&SUCCEEDED(hr)&&!swapPending){
        entrySubmitted=true;
        // WUC wakes the UI on commit completion; native DComp can commit now.
        dirty=EntryCommitReady();
        return;
    }
    dirty = moving || busy || barsMoving || midFading || drag != Drag::None || inkDue > 0 || leaving || (!editing && appear.target <= 0) || doneAfterPresent || studioDoneAfterPresent;
    if(doneAfterPresent&&SUCCEEDED(hr)&&!swapPending){doneAfterPresent=false;if(onDone)onDone();}
}
