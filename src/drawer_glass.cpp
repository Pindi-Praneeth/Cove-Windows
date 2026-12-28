// Glass appearance: the panel sits on a live blur of whatever is behind it, cut to the exact panel shape.
// The fullscreen stage uses the same pieces, its blur simply covers the whole screen.
// Drawer content uses the same compositor across theme changes; the host backdrop is only activated for glass.
// windows headers first: they declare their own Color, which must not bind to ours from gfx.h
#include <windows.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <dwmapi.h>
#include <DispatcherQueue.h>
#include <windows.graphics.interop.h>
#include <windows.ui.composition.interop.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Numerics.h>
#include <winrt/Windows.Graphics.h>
#include <winrt/Windows.Graphics.DirectX.h>
#include <winrt/Windows.System.h>
#include <winrt/Windows.UI.Composition.Desktop.h>
#include <winrt/Windows.UI.Composition.h>

#include "drawer.h"
#include "deskpill.h"


namespace WUC = winrt::Windows::UI::Composition;
namespace abi = ABI::Windows::UI::Composition;

namespace {

constexpr DWORD kUseHostBackdrop = 17; // DWMWA_USE_HOSTBACKDROPBRUSH, older sdks don't name it

bool EnsureQueue() { // composition needs a dispatcher queue on the ui thread, made once on first use
    static const bool ok = [] {
        if (winrt::Windows::System::DispatcherQueue::GetForCurrentThread()) return true;
        using MakeQueue = HRESULT(WINAPI*)(DispatcherQueueOptions, ABI::Windows::System::IDispatcherQueueController**);
        HMODULE lib = LoadLibraryExW(L"CoreMessaging.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32); // loaded only once glass is used
        auto make = lib ? reinterpret_cast<MakeQueue>(GetProcAddress(lib, "CreateDispatcherQueueController")) : nullptr;
        if (!make) return false;
        DispatcherQueueOptions o = {sizeof(o), DQTYPE_THREAD_CURRENT, DQTAT_COM_NONE}; // com is already set up on this thread
        ABI::Windows::System::IDispatcherQueueController* q = nullptr;
        return SUCCEEDED(make(o, &q)); // kept on purpose: it lives as long as the ui thread
    }();
    return ok;
}

struct ShapeSource // hands our d2d outline to composition as a clip path
    : winrt::implements<ShapeSource, winrt::Windows::Graphics::IGeometrySource2D, ABI::Windows::Graphics::IGeometrySource2DInterop> {
    ComPtr<ID2D1Geometry> geo;
    explicit ShapeSource(ID2D1Geometry* g) : geo(g) {}
    HRESULT __stdcall GetGeometry(ID2D1Geometry** value) override { return geo.CopyTo(value); }
    HRESULT __stdcall TryGetGeometryUsingFactory(ID2D1Factory*, ID2D1Geometry** value) override {
        *value = nullptr;
        return E_NOTIMPL;
    }
};

WUC::CompositionSurfaceBrush PixelBrush(const WUC::Compositor& comp, const WUC::ICompositionSurface& surface) { // 1:1 pixels, top-left
    auto b = comp.CreateSurfaceBrush(surface);
    b.Stretch(WUC::CompositionStretch::None);
    b.HorizontalAlignmentRatio(0);
    b.VerticalAlignmentRatio(0);
    return b;
}

}

struct Drawer::Glass {
    WUC::Compositor comp{nullptr};
    WUC::Desktop::DesktopWindowTarget target{nullptr};
    WUC::SpriteVisual frost{nullptr}; // the blur layer, its opacity is the blur setting
    WUC::CompositionPathGeometry outline{nullptr}; // clips the blur to the panel shape
    WUC::CompositionGraphicsDevice gfx{nullptr};
    WUC::CompositionDrawingSurface surface{nullptr}; // our frame, updated in the same composition batch as the outline
    WUC::SpriteVisual content{nullptr}; // shows the surface
    WUC::ContainerVisual root{nullptr};
    bool filled = false; // a new surface must be drawn whole once before it accepts partial updates
    bool attached = false;
    bool backdropWanted = false, backdropActive = false;
    float blurShown = -1;
    ComPtr<ID2D1Geometry> masked; // the outline the blur is cut to now, held so its address can't be reused by another
    D2D1_MATRIX_3X2_F maskXf{};
};

bool Drawer::OpenGlass(const DXGI_SWAP_CHAIN_DESC1& desc) {
    try {
        if (!EnsureQueue()) return false;
        auto g = std::make_unique<Glass>();

        g->comp = WUC::Compositor();
        auto desktopInterop = g->comp.as<abi::Desktop::ICompositorDesktopInterop>();
        winrt::check_hresult(desktopInterop->CreateDesktopWindowTarget(hwnd, TRUE, reinterpret_cast<abi::Desktop::IDesktopWindowTarget**>(winrt::put_abi(g->target))));
        ComPtr<ID2D1Device> dev;
        ctx->GetDevice(&dev);
        winrt::check_hresult(g->comp.as<abi::ICompositorInterop>()->CreateGraphicsDevice(dev.Get(), reinterpret_cast<abi::ICompositionGraphicsDevice**>(winrt::put_abi(g->gfx))));
        g->surface = g->gfx.CreateDrawingSurface({(float)desc.Width, (float)desc.Height}, winrt::Windows::Graphics::DirectX::DirectXPixelFormat::B8G8R8A8UIntNormalized,
                                                 winrt::Windows::Graphics::DirectX::DirectXAlphaMode::Premultiplied);

        winrt::Windows::Foundation::Numerics::float2 size{(float)desc.Width, (float)desc.Height};
        // what's behind the window, blurred by windows itself. a backdrop can't sit inside a mask brush, so the shape clips the visual instead
        auto frost = g->comp.CreateSpriteVisual();
        frost.Size(size);
        // No backdrop brush is made for a solid theme. GlassBackdrop enables it on demand.
        g->outline = g->comp.CreatePathGeometry();
        frost.Clip(g->comp.CreateGeometricClip(g->outline));
        frost.IsVisible(false); // until the first frame hands us a shape
        auto content = g->comp.CreateSpriteVisual(); // everything we draw, on top of the blur
        content.Size(size);
        content.Brush(PixelBrush(g->comp, g->surface));
        auto root = g->comp.CreateContainerVisual();
        root.Size(size);
        g->frost = frost;
        g->content = content;
        g->root = root;
        root.Children().InsertAtBottom(frost);
        root.Children().InsertAtTop(content);
        // Attach only after the first completed draw, not an empty surface.
        glass = g.release();
        return true;
    } catch (...) {
        BOOL disabled=FALSE;
        DwmSetWindowAttribute(hwnd,kUseHostBackdrop,&disabled,sizeof(disabled));
        return false; // no composition: the caller falls back to the plain path
    }
}

bool Drawer::GlassResize(UINT w, UINT h) {
    if (!glass || !glass->surface) return false;
    try {
        glass->surface.Resize({(int32_t)w, (int32_t)h}); // keeps its place; only how far it reaches changes
        winrt::Windows::Foundation::Numerics::float2 size{(float)w, (float)h};
        glass->frost.Size(size);
        glass->content.Size(size);
        glass->root.Size(size);
        glass->filled = false; // a resized surface wants one whole draw first
        return true;
    } catch (...) {
        return false;
    }
}

bool Drawer::GlassRenew(ID2D1Device* dev) {
    if (!glass) return false;
    if (!dev) { // let go of the old device: its surface leaves the content visual, the blur stays
        try {
            glass->content.Brush(nullptr);
            if (glass->surface) glass->surface.Close();
            if (glass->gfx) glass->gfx.Close();
        } catch (...) {
        }
        glass->surface = nullptr;
        glass->gfx = nullptr;
        return true;
    }
    try {
        winrt::check_hresult(glass->comp.as<abi::ICompositorInterop>()->CreateGraphicsDevice(dev, reinterpret_cast<abi::ICompositionGraphicsDevice**>(winrt::put_abi(glass->gfx))));
        glass->surface = glass->gfx.CreateDrawingSurface({(float)surfW, (float)surfH}, winrt::Windows::Graphics::DirectX::DirectXPixelFormat::B8G8R8A8UIntNormalized,
                                                         winrt::Windows::Graphics::DirectX::DirectXAlphaMode::Premultiplied);
        glass->content.Brush(PixelBrush(glass->comp, glass->surface)); // lands in the same batch as the frame drawn into it next
        glass->filled = false; // a new surface is drawn whole first
        return true;
    } catch (...) {
        return false;
    }
}

bool Drawer::GlassBackdrop(bool want) {
    if (!glass) return false;
    auto& g = *glass;
    if (want == g.backdropWanted) return g.backdropActive;
    g.backdropWanted = want;
    g.backdropActive = false;
    g.masked.Reset();
    try {
        g.frost.IsVisible(false);
        if (!want) {
            g.frost.Brush(nullptr);
            BOOL off = FALSE;
            DwmSetWindowAttribute(hwnd, kUseHostBackdrop, &off, sizeof(off));
            return false;
        }
        BOOL on = TRUE;
        if (FAILED(DwmSetWindowAttribute(hwnd, kUseHostBackdrop, &on, sizeof(on)))) return false;
        g.frost.Brush(g.comp.CreateHostBackdropBrush());
        g.backdropActive = true;
        return true;
    } catch (...) {
        BOOL off = FALSE;
        DwmSetWindowAttribute(hwnd, kUseHostBackdrop, &off, sizeof(off));
        return false; // opaque material fallback; no device teardown or retries each frame
    }
}

bool Drawer::GlassReady() const {
    return glass && glass->backdropActive && glass->masked;
}

bool Drawer::GlassMask(ID2D1Geometry* shape) {
    if (!glass || !glass->backdropActive) return false;
    const bool ready = GlassReady();
    D2D1_MATRIX_3X2_F xf = shapeXform * D2D1::Matrix3x2F::Scale(scale, scale);
    if (shape && shape == glass->masked.Get() && !memcmp(&xf, &glass->maskXf, sizeof(xf))) return false;
    ComPtr<ID2D1Factory> f;
    ComPtr<ID2D1TransformedGeometry> placed;
    ctx->GetFactory(&f);
    bool ok = shape && SUCCEEDED(f->CreateTransformedGeometry(shape, xf, &placed));
    D2D1_RECT_F box{};
    ok = ok && SUCCEEDED(placed->GetBounds(nullptr, &box)) && box.right - box.left >= 4 && box.bottom - box.top >= 4;
    try {
        if (ok) glass->outline.Path(WUC::CompositionPath(winrt::make<ShapeSource>(placed.Get())));
        glass->frost.IsVisible(ok);
    } catch (...) {
        ok = false;
        try { glass->frost.IsVisible(false); } catch (...) {}
    }
    glass->masked = ok ? shape : nullptr;
    glass->maskXf = xf;
    return ready != ok; // next frame can safely vary body opacity (or restore fallback)
}

bool Drawer::GlassPresent() {
    if (!glass || !glass->surface) return false;
    try {
    auto interop = glass->surface.as<abi::ICompositionDrawingSurfaceInterop>();
    ComPtr<IDXGISurface> dst;
    POINT off = {};
    D2D1_RECT_F vis = Visible();
    D2D1_SIZE_U full = backBuf->GetPixelSize();
    RECT update = {(LONG)(std::max)(0.0f, std::floor(vis.left * scale)), (LONG)(std::max)(0.0f, std::floor(vis.top * scale)), // the pill's slice, not the whole strip left of it
                   (LONG)(std::min)((UINT32)std::ceil(vis.right * scale), full.width), (LONG)(std::min)((UINT32)std::ceil(vis.bottom * scale), full.height)};
    bool part = glass->filled && update.right > update.left && update.bottom > update.top; // only what the window shows, once the surface has been filled whole
    if (!part || FAILED(interop->BeginDraw(&update, IID_PPV_ARGS(&dst), &off))) {
        part = false;
        if (FAILED(interop->BeginDraw(nullptr, IID_PPV_ARGS(&dst), &off))) return false; // surface lost: the next frame tries again
    }
    D2D1_BITMAP_PROPERTIES1 bp = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW,
                                                         D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
    ComPtr<ID2D1Bitmap1> into;
    bool copied = false;
    if (SUCCEEDED(ctx->CreateBitmapFromDxgiSurface(dst.Get(), &bp, &into))) {
        D2D1_POINT_2U at = {(UINT32)off.x, (UINT32)off.y}; // the surface may live inside a shared atlas
        D2D1_RECT_U src = part ? D2D1_RECT_U{(UINT32)update.left, (UINT32)update.top, (UINT32)update.right, (UINT32)update.bottom} : D2D1_RECT_U{0, 0, full.width, full.height};
        copied = SUCCEEDED(into->CopyFromBitmap(&at, backBuf.Get(), &src));
    }
    const HRESULT end = interop->EndDraw();
    if (!copied || FAILED(end)) return false;
    glass->filled = true;
    if (!glass->attached) {
        glass->target.Root(glass->root);
        glass->attached = true;
    }
    return true;
    } catch (...) { return false; }
}

void Drawer::GlassBlur(float amount) {
    if (!glass || !glass->backdropActive || !glass->frost || amount == glass->blurShown) return;
    try {
        glass->frost.Opacity(amount); // 0 = clear glass, 1 = full backdrop blur
        glass->blurShown = amount;
    } catch (...) {}
}

void Drawer::FreeGlass() {
    if (!glass) return;
    BOOL hostBackdrop = FALSE; // dark and light don't need dwm sampling what's behind us
    DwmSetWindowAttribute(hwnd, kUseHostBackdrop, &hostBackdrop, sizeof(hostBackdrop));
    try { // closed outright: only dropping them leaves windows to clean up later, and meanwhile the empty glass layer covers what's drawn next
        glass->target.Root(nullptr);
        glass->target.Close();
        if (glass->surface) glass->surface.Close(); // a renewal that failed half way left these empty
        if (glass->gfx) glass->gfx.Close();
        glass->comp.Close();
    } catch (...) {
    }
    delete glass;
    glass = nullptr;
}

struct Stage::Glass {
    WUC::Compositor comp{nullptr};
    WUC::Desktop::DesktopWindowTarget target{nullptr};
    WUC::ContainerVisual root{nullptr}; // the blur and the frame together, so they leave together
};

bool Stage::OpenGlass(UINT pxW, UINT pxH) {
    try {
        if (!EnsureQueue()) return false;
        auto g = std::make_unique<Glass>();
        BOOL hostBackdrop = TRUE;
        DwmSetWindowAttribute(hwnd, kUseHostBackdrop, &hostBackdrop, sizeof(hostBackdrop));
        g->comp = WUC::Compositor();
        auto desk = g->comp.as<abi::Desktop::ICompositorDesktopInterop>();
        winrt::check_hresult(desk->CreateDesktopWindowTarget(hwnd, TRUE, reinterpret_cast<abi::Desktop::IDesktopWindowTarget**>(winrt::put_abi(g->target))));
        WUC::ICompositionSurface main{nullptr};
        winrt::check_hresult(g->comp.as<abi::ICompositorInterop>()->CreateCompositionSurfaceForSwapChain(
            swap.Get(), reinterpret_cast<abi::ICompositionSurface**>(winrt::put_abi(main))));
        winrt::Windows::Foundation::Numerics::float2 size{(float)pxW, (float)pxH};
        auto frost = g->comp.CreateSpriteVisual(); // the desktop behind, blurred by windows, edge to edge
        frost.Size(size);
        frost.Brush(g->comp.CreateHostBackdropBrush());
        auto content = g->comp.CreateSpriteVisual();
        content.Size(size);
        content.Brush(PixelBrush(g->comp, main));
        auto root = g->comp.CreateContainerVisual();
        root.Size(size);
        root.Children().InsertAtBottom(frost);
        root.Children().InsertAtTop(content);
        g->target.Root(root);
        g->root = root;
        glass = g.release();
        return true;
    } catch (...) {
        return false; // the caller falls back to the dark room
    }
}

bool Stage::GlassLeave(float seconds, float cx, float cy) {
    try {
        auto& c = glass->comp;
        auto out = c.CreateCubicBezierEasingFunction({0.2f, 0.0f}, {0.2f, 1.0f}); // quick, then settling
        auto smooth = c.CreateCubicBezierEasingFunction({0.45f, 0.0f}, {0.55f, 1.0f});
        auto span = std::chrono::duration_cast<winrt::Windows::Foundation::TimeSpan>(std::chrono::duration<float>(seconds));
        glass->root.CenterPoint({cx, cy, 0});
        auto shrink = c.CreateVector3KeyFrameAnimation(); // a few percent back toward the bezel as it fades
        shrink.InsertKeyFrame(1.0f, {0.93f, 0.93f, 1.0f}, out);
        shrink.Duration(span);
        auto fade = c.CreateScalarKeyFrameAnimation();
        fade.InsertKeyFrame(1.0f, 0.0f, smooth);
        fade.Duration(span);
        glass->root.StartAnimation(L"Scale", shrink);
        glass->root.StartAnimation(L"Opacity", fade);
        return true;
    } catch (...) {
        return false;
    }
}

void Stage::FreeGlass() {
    delete glass; // the window goes right after, no need to reset the dwm attribute
    glass = nullptr;
}

// Cove compact island: a genuine host backdrop, clipped to the rendered curve.
struct DeskPill::HostGlass {
    WUC::Compositor comp{nullptr};
    WUC::Desktop::DesktopWindowTarget target{nullptr};
    WUC::SpriteVisual frost{nullptr}, content{nullptr};
    WUC::ContainerVisual root{nullptr};
    WUC::CompositionPathGeometry outline{nullptr};
    ComPtr<ID2D1Geometry> masked;
    D2D1_MATRIX_3X2_F last{};
    UINT width=0,height=0;
    float offsetX=0,offsetY=0,blur=-1;
    bool backdropWanted=false,backdropActive=false,attached=false;
    winrt::Windows::Foundation::IAsyncAction entryCommit{nullptr};
};

bool DeskPill::CreateHostGlass() {
    try {
        if(!EnsureQueue()) return false;
        auto g=std::make_unique<HostGlass>();
        g->comp=WUC::Compositor();
        auto desktopInterop=g->comp.as<abi::Desktop::ICompositorDesktopInterop>();
        winrt::check_hresult(desktopInterop->CreateDesktopWindowTarget(hwnd,TRUE,reinterpret_cast<abi::Desktop::IDesktopWindowTarget**>(winrt::put_abi(g->target))));
        g->frost=g->comp.CreateSpriteVisual();
        g->outline=g->comp.CreatePathGeometry();
        g->frost.Clip(g->comp.CreateGeometricClip(g->outline));
        g->frost.IsVisible(false);
        g->content=g->comp.CreateSpriteVisual();
        g->root=g->comp.CreateContainerVisual();
        g->root.Children().InsertAtBottom(g->frost);
        g->root.Children().InsertAtTop(g->content);
        hostGlass=g.release();
        swapPending=true; // attach only after the first valid present
        return true;
    } catch (...) {
        BOOL enabled=FALSE;
        DwmSetWindowAttribute(hwnd,kUseHostBackdrop,&enabled,sizeof(enabled));
        return false;
    }
}

bool DeskPill::HostBackdrop(bool want) {
    if(!hostGlass)return false;
    auto& g=*hostGlass;
    if(want==g.backdropWanted)return g.backdropActive;
    g.backdropWanted=want;g.backdropActive=false;g.masked.Reset();
    try {
        g.frost.IsVisible(false);
        if(!want){g.frost.Brush(nullptr);BOOL off=FALSE;DwmSetWindowAttribute(hwnd,kUseHostBackdrop,&off,sizeof(off));return false;}
        BOOL on=TRUE;
        if(FAILED(DwmSetWindowAttribute(hwnd,kUseHostBackdrop,&on,sizeof(on))))return false;
        g.frost.Brush(g.comp.CreateHostBackdropBrush());g.backdropActive=true;return true;
    }catch(...){BOOL off=FALSE;DwmSetWindowAttribute(hwnd,kUseHostBackdrop,&off,sizeof(off));return false;}
}
bool DeskPill::HostBackdropReady() const {
    if(!hostGlass||!hostGlass->backdropActive||!hostGlass->masked)return false;
    // Entry's first frame repeats the live body at the same monitor pose.
    // Its existing frost stays visible until its new clip and buffer commit.
    if(entryPending&&hostGlass->attached)return true;
    return hostGlass->width==bufW&&hostGlass->height==bufH&&
        hostGlass->offsetX==(view.x-windowView.x)*scale&&hostGlass->offsetY==(view.y-windowView.y)*scale;
}
bool DeskPill::HostSwapPresented(){
    if(!hostGlass)return false;
    auto& g=*hostGlass;
    try {
        WUC::ICompositionSurface surface{nullptr};
        winrt::check_hresult(g.comp.as<abi::ICompositorInterop>()->CreateCompositionSurfaceForSwapChain(swap.Get(),reinterpret_cast<abi::ICompositionSurface**>(winrt::put_abi(surface))));
        winrt::Windows::Foundation::Numerics::float2 size{(float)bufW,(float)bufH};
        const winrt::Windows::Foundation::Numerics::float3 offset{(view.x-windowView.x)*scale,(view.y-windowView.y)*scale,0};
        const bool contentMoved=!g.attached||g.width!=bufW||g.height!=bufH||g.offsetX!=offset.x||g.offsetY!=offset.y;
        g.content.Size(size);g.root.Size({(float)(monitor.right-monitor.left),(float)(monitor.bottom-monitor.top)});g.frost.Size(size);g.width=bufW;g.height=bufH;
        g.content.Brush(PixelBrush(g.comp,surface));g.content.Offset(offset);
        if(contentMoved){
            if(entryPending&&g.backdropActive&&g.masked&&body){
                const D2D1_MATRIX_3X2_F xf=Local(drawnPose)*D2D1::Matrix3x2F::Scale(scale,scale);
                ComPtr<ID2D1TransformedGeometry> placedShape;
                if(SUCCEEDED(gfx::D2D()->CreateTransformedGeometry(body.Get(),xf,&placedShape))){
                    g.outline.Path(WUC::CompositionPath(winrt::make<ShapeSource>(placedShape.Get())));
                    g.frost.Offset(offset);g.frost.IsVisible(true);g.masked=body;g.last=xf;
                }
            }else{g.frost.Offset(offset);g.frost.IsVisible(false);g.masked.Reset();glassBlend=0.f;}
        }
        g.offsetX=offset.x;g.offsetY=offset.y;
        if(!g.attached){g.target.Root(g.root);g.attached=true;}
        if(entryPending){
            // The compositor batches surface, size and offset. Its completion
            // wakes the UI without a fixed sleep or a frame-loop spin.
            try{
                g.entryCommit=g.comp.RequestCommitAsync();
                const HWND notify=hwnd;
                g.entryCommit.Completed([notify](const winrt::Windows::Foundation::IAsyncAction&,winrt::Windows::Foundation::AsyncStatus){PostMessageW(notify,kEntryCommitMsg,0,0);});
            }catch(...){g.entryCommit=nullptr;}
        }
        return true;
    }catch(...){return false;}
}
bool DeskPill::EntryCommitReady(){
    if(!hostGlass){if(dev&&dev->dcomp)dev->dcomp->WaitForCommitCompletion();return true;}
    auto& commit=hostGlass->entryCommit;
    if(!commit)return true;
    try{
        if(commit.Status()==winrt::Windows::Foundation::AsyncStatus::Started)return false;
    }catch(...){}
    commit=nullptr;return true;
}
void DeskPill::HostGlassMask(ID2D1Geometry* shape,const D2D1_MATRIX_3X2_F& matrix) {
    if(swapPending||!hostGlass||!hostGlass->backdropActive)return;
    auto& g=*hostGlass;
    try{
        if(!swapPending&&(g.width!=bufW || g.height!=bufH)){
            winrt::Windows::Foundation::Numerics::float2 size{(float)bufW,(float)bufH};
            g.root.Size({(float)(monitor.right-monitor.left),(float)(monitor.bottom-monitor.top)});g.frost.Size(size);g.content.Size(size);
            g.width=bufW;g.height=bufH;
        }
        float blur=model.GlassBlur()/100.f;
        if(g.blur!=blur){g.frost.Opacity(blur);g.blur=blur;}
        const D2D1_MATRIX_3X2_F xf=matrix*D2D1::Matrix3x2F::Scale(scale,scale);
        if(shape==g.masked.Get()&&!memcmp(&xf,&g.last,sizeof(xf)))return;
        ComPtr<ID2D1TransformedGeometry> placedShape;
        bool ok=shape && SUCCEEDED(gfx::D2D()->CreateTransformedGeometry(shape,xf,&placedShape));
        if(ok)g.outline.Path(WUC::CompositionPath(winrt::make<ShapeSource>(placedShape.Get())));
        g.frost.IsVisible(ok);
        g.masked=ok?shape:nullptr;g.last=xf;
    }catch(...){try{g.frost.IsVisible(false);}catch(...){}g.masked.Reset();}
}
void DeskPill::ReleaseHostGlass(){
    if(!hostGlass)return;
    BOOL enabled=FALSE;
    DwmSetWindowAttribute(hwnd,kUseHostBackdrop,&enabled,sizeof(enabled));
    try{hostGlass->target.Root(nullptr);hostGlass->target.Close();hostGlass->comp.Close();}catch(...){}
    delete hostGlass;hostGlass=nullptr;
}
