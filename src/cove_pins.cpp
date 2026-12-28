#include "app_icons.h"
// Optional floating views, refreshed by the existing one-second tick.
#include "pages.h"
#include "glyphs.h"
#include "anim.h"
#include "cove_logic.h"
#include "completion.h"
#include "pin_rail.h"
#include "pin_placement.h"
#include <shellscalingapi.h>
#include "pin_media_controls.h"
#include <windowsx.h>
#include <array>
#include <dwmapi.h>
#include <oleacc.h>
#include <cmath>
namespace cove {
namespace {
struct PinAppearance {
    int look=0, font=0, back=0, accent=0;
    bool contrast=false;
    bool operator==(const PinAppearance&) const = default;
};
PinAppearance Appearance(const Model& m) {
    // Floating tools remain opaque and use the existing base palette rules.
    // Use effective Windows/forwarded values for their supported accents.
    const int look=m.Look();
    return {look==1?1:3,m.textFace,look==3?m.CustomBg():0x151B20,
            m.AccentMode()!=0?m.AccentHex():0x72CABE,m.HighContrast()};
}
// Owner-drawn rows inside the native popup keep native focus, keyboard,
// dismissal and monitor placement. High contrast and screen-reader modes
// retain the unmodified Windows presentation. Merely enabling the default
// screen-reader support does not mean a screen reader is active; owner-drawn
// rows publish MSAA names regardless of this preference.
bool UseThemedPinMenu(const Model& model,bool screenReaderActive){
    return !screenReaderActive&&!model.HighContrast();
}
struct PinMenuStyle {
    Theme palette;
    UINT dpi;
    HFONT font=nullptr;
    HBRUSH background=nullptr;
    std::array<MSAAMENUINFO,5> names{}; // lifetime spans TrackPopupMenu
    explicit PinMenuStyle(const Model& model,HWND hwnd):dpi(GetDpiForWindow(hwnd)){
        const auto a=Appearance(model);Seed seed=theme::FromCol(Color::Rgb(static_cast<uint32_t>(a.accent)));
        seed.look=a.look;seed.bg=a.back;palette=Theme::From(seed);
        NONCLIENTMETRICSW metrics{sizeof(metrics)};
        if(SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS,sizeof(metrics),&metrics,0,dpi))
            font=CreateFontIndirectW(&metrics.lfMenuFont);
        background=CreateSolidBrush(Rgb(palette.bg));
    }
    ~PinMenuStyle(){if(font)DeleteObject(font);if(background)DeleteObject(background);}
    PinMenuStyle(const PinMenuStyle&)=delete;
    PinMenuStyle& operator=(const PinMenuStyle&)=delete;
    static COLORREF Rgb(Color color){
        auto channel=[](float value){return static_cast<BYTE>(std::lround(std::clamp(value,0.f,1.f)*255.f));};
        return RGB(channel(color.r),channel(color.g),channel(color.b));
    }
    int Px(int dip) const {return MulDiv(dip,static_cast<int>(dpi),96);}
};
constexpr const wchar_t* DockLabels[]={L"Pin on screen",L"Auto-hide at left edge",L"Auto-hide at right edge",L"Hide widget"};
// Shape the actual native popup, not each painted row. Scope the hook to
// this TrackPopupMenu invocation and preserve native keyboard/MSAA behavior.
// Win32 may reuse its menu HWND, so restore the original region afterward.
constexpr int kPinMenuRadius=12;
constexpr UINT kPinMenuSeparator=5;
// Paint only the window's nonclient area and a narrow outer ring. Native
// menu rows, keyboard routing, MSAA and the modal menu loop stay intact.
COLORREF MenuRule(const PinMenuStyle& style){
    return PinMenuStyle::Rgb(style.palette.bg.Mix(style.palette.textDim,.23f));
}
bool PaintPinMenuFrame(HDC dc,RECT bounds,RECT client,const PinMenuStyle& style){
    const int d=style.Px(kPinMenuRadius)*2;
    const int inset=std::max(2,style.Px(2));
    HRGN shape=CreateRoundRectRgn(bounds.left,bounds.top,bounds.right+1,bounds.bottom+1,d,d);
    HRGN ring=CreateRoundRectRgn(bounds.left+inset,bounds.top+inset,bounds.right-inset+1,bounds.bottom-inset+1,
        std::max(1,d-2*inset),std::max(1,d-2*inset));
    HRGN mask=CreateRectRgn(client.left,client.top,client.right,client.bottom);
    HRGN paint=CreateRectRgn(0,0,0,0);
    HBRUSH edge=CreateSolidBrush(MenuRule(style));
    bool ok=false;
    if(shape&&ring&&mask&&paint&&style.background&&edge&&
       CombineRgn(paint,shape,mask,RGN_DIFF)!=ERROR&&CombineRgn(ring,shape,ring,RGN_DIFF)!=ERROR&&
       CombineRgn(paint,paint,ring,RGN_OR)!=ERROR){
        ok=FillRgn(dc,paint,style.background)!=FALSE;
        ok=FrameRgn(dc,shape,edge,1,1)!=FALSE&&ok;
    }
    if(edge)DeleteObject(edge);if(paint)DeleteObject(paint);if(mask)DeleteObject(mask);
    if(ring)DeleteObject(ring);if(shape)DeleteObject(shape);
    return ok;
}
bool PaintPinMenuFrame(HWND window,HDC supplied,const PinMenuStyle& style){
    RECT wr{},client{};POINT at{};
    if(!GetWindowRect(window,&wr)||!GetClientRect(window,&client)||!ClientToScreen(window,&at))return false;
    OffsetRect(&client,at.x-wr.left,at.y-wr.top);
    HDC dc=supplied?supplied:GetWindowDC(window);
    if(!dc)return false;
    const bool ok=PaintPinMenuFrame(dc,RECT{0,0,wr.right-wr.left,wr.bottom-wr.top},client,style);
    if(!supplied)ReleaseDC(window,dc);
    return ok;
}
bool RoundPinMenuWindow(HWND window,int radius,int width=0,int height=0){
    RECT rect{};if(!GetWindowRect(window,&rect))return false;
    if(width<=0||height<=0){width=static_cast<int>(rect.right-rect.left);height=static_cast<int>(rect.bottom-rect.top);}
    if(width<=radius*2||height<=radius*2)return false;
    HRGN region=CreateRoundRectRgn(0,0,width+1,height+1,radius*2,radius*2);
    if(!region)return false;
    if(SetWindowRgn(window,region,FALSE))return true;
    DeleteObject(region);return false;
}
struct PinMenuCorners {
    static thread_local PinMenuCorners* current;
    HHOOK hook=nullptr;
    HWND shaped=nullptr;
    HRGN original=nullptr;
    SIZE size{};
    bool busy=false,hadRegion=false;
    PinMenuCorners* previous=nullptr;
    const PinMenuStyle* style=nullptr;
    WNDPROC priorProc=nullptr;
    explicit PinMenuCorners(const PinMenuStyle* appearance):style(appearance){
        if(!style)return;
        previous=current;current=this;
        hook=SetWindowsHookExW(WH_CALLWNDPROC,Proc,nullptr,GetCurrentThreadId());
        if(!hook)current=previous;
    }
    ~PinMenuCorners(){
        if(!hook)return;
        UnhookWindowsHookEx(hook);
        if(shaped&&IsWindow(shaped)&&GetWindowThreadProcessId(shaped,nullptr)==GetCurrentThreadId()){
            if(priorProc&&GetWindowLongPtrW(shaped,GWLP_WNDPROC)==reinterpret_cast<LONG_PTR>(FrameProc))
                SetWindowLongPtrW(shaped,GWLP_WNDPROC,reinterpret_cast<LONG_PTR>(priorProc));
            if(hadRegion&&original){if(SetWindowRgn(shaped,original,FALSE))original=nullptr;}
            else SetWindowRgn(shaped,nullptr,FALSE);
        }
        current=previous;
        if(original)DeleteObject(original);
    }
    PinMenuCorners(const PinMenuCorners&)=delete;
    PinMenuCorners& operator=(const PinMenuCorners&)=delete;
    static LRESULT CALLBACK Proc(int code,WPARAM wp,LPARAM lp){
        if(code>=0&&current&&!current->busy&&lp){
            const auto& message=*reinterpret_cast<const CWPSTRUCT*>(lp);
            if(message.message==WM_WINDOWPOSCHANGING||message.message==WM_SHOWWINDOW){
                wchar_t cls[16]{};
                if(GetClassNameW(message.hwnd,cls,16)&&wcscmp(cls,L"#32768")==0){
                    const auto* pos=message.message==WM_WINDOWPOSCHANGING?reinterpret_cast<const WINDOWPOS*>(message.lParam):nullptr;
                    current->Shape(message.hwnd,pos&&!(pos->flags&SWP_NOSIZE)?pos->cx:0,pos&&!(pos->flags&SWP_NOSIZE)?pos->cy:0);
                }
            }
        }
        return CallNextHookEx(nullptr,code,wp,lp);
    }
    static LRESULT CALLBACK FrameProc(HWND window,UINT msg,WPARAM wp,LPARAM lp){
        auto* scope=current;
        if(!scope||scope->shaped!=window||!scope->priorProc)return DefWindowProcW(window,msg,wp,lp);
        if(msg==WM_NCPAINT&&PaintPinMenuFrame(window,nullptr,*scope->style))return 0;
        if(msg==WM_NCACTIVATE&&PaintPinMenuFrame(window,nullptr,*scope->style))return TRUE;
        const auto result=CallWindowProcW(scope->priorProc,window,msg,wp,lp);
        if(msg==WM_PAINT)PaintPinMenuFrame(window,nullptr,*scope->style);
        else if(msg==WM_PRINT&&(lp&PRF_NONCLIENT))PaintPinMenuFrame(window,reinterpret_cast<HDC>(wp),*scope->style);
        else if(msg==WM_NCDESTROY){scope->shaped=nullptr;scope->priorProc=nullptr;}
        return result;
    }
    void Shape(HWND window,int width,int height){
        RECT rect{};if(!GetWindowRect(window,&rect))return;
        SIZE next{width>0?width:rect.right-rect.left,height>0?height:rect.bottom-rect.top};
        if(next.cx<=0||next.cy<=0||(shaped==window&&size.cx==next.cx&&size.cy==next.cy))return;
        busy=true;
        if(!shaped){
            if(original)DeleteObject(original);
            original=CreateRectRgn(0,0,0,0);
            hadRegion=original&&GetWindowRgn(window,original)!=ERROR;
            shaped=window;
            // This private, same-thread popup belongs to the single
            // TrackPopupMenu call. Intercept just its border painting.
            const auto old=GetWindowLongPtrW(window,GWLP_WNDPROC);
            if(old&&SetWindowLongPtrW(window,GWLP_WNDPROC,reinterpret_cast<LONG_PTR>(FrameProc)))
                priorProc=reinterpret_cast<WNDPROC>(old);
        }
        const UINT dpi=GetDpiForWindow(window);
        if(shaped==window&&RoundPinMenuWindow(window,MulDiv(kPinMenuRadius,static_cast<int>(dpi?dpi:96u),96),static_cast<int>(next.cx),static_cast<int>(next.cy)))size=next;
        busy=false;
    }
};
thread_local PinMenuCorners* PinMenuCorners::current=nullptr;
bool PopulatePinMenu(HMENU menu,int dock) {
    for(UINT id=1;id<=3;++id)
        if(!AppendMenuW(menu,MF_STRING|(dock==static_cast<int>(id)-1?MF_CHECKED:0),id,DockLabels[id-1]))return false;
    return AppendMenuW(menu,MF_SEPARATOR,0,nullptr)&&AppendMenuW(menu,MF_STRING,4,DockLabels[3]);
}
bool StylePinMenu(HMENU menu,PinMenuStyle& s) {
    // MSAA names remain available even when Windows renders owner-drawn rows.
    MENUINFO info{sizeof(info)};info.fMask=MIM_BACKGROUND;info.hbrBack=s.background;
    if(!s.background||!SetMenuInfo(menu,&info))return false;
    for(UINT id=1;id<=4;++id){
        MENUITEMINFOW entry{sizeof(entry)};entry.fMask=MIIM_FTYPE;
        if(!GetMenuItemInfoW(menu,id,FALSE,&entry))return false;
        auto& name=s.names[id-1];
        name.dwMSAASignature=MSAA_MENU_SIG;
        name.cchWText=static_cast<DWORD>(wcslen(DockLabels[id-1]));
        name.pszWText=const_cast<wchar_t*>(DockLabels[id-1]);
        entry.fMask|=MIIM_DATA;entry.fType|=MFT_OWNERDRAW;entry.dwItemData=reinterpret_cast<ULONG_PTR>(&name);
        if(!SetMenuItemInfoW(menu,id,FALSE,&entry))return false;
    }
    // Native separators are painted by Windows in a high-contrast line.
    // For the themed presentation only, use a disabled owner-drawn row;
    // the unmodified native separator remains in accessibility fallback.
    auto& separator=s.names[4];
    separator.dwMSAASignature=MSAA_MENU_SIG;separator.cchWText=0;
    separator.pszWText=const_cast<wchar_t*>(L"");
    MENUITEMINFOW line{sizeof(line)};
    line.fMask=MIIM_FTYPE|MIIM_ID|MIIM_STATE|MIIM_DATA;
    line.fType=MFT_OWNERDRAW;line.wID=kPinMenuSeparator;line.fState=MFS_DISABLED|MFS_GRAYED;
    line.dwItemData=reinterpret_cast<ULONG_PTR>(&separator);
    return SetMenuItemInfoW(menu,3,TRUE,&line)!=FALSE;
}
bool MeasurePinMenu(const PinMenuStyle& s,HWND hwnd,MEASUREITEMSTRUCT& measure){
    if(measure.CtlType!=ODT_MENU||measure.itemID<1||measure.itemID>kPinMenuSeparator)return false;
    if(measure.itemID==kPinMenuSeparator){measure.itemWidth=1;measure.itemHeight=static_cast<UINT>(s.Px(12));return true;}
    HDC dc=GetDC(hwnd);int textWidth=s.Px(154),textHeight=s.Px(15);
    if(dc){
        int saved=SaveDC(dc);
        if(s.font)SelectObject(dc,s.font);
        SIZE size{};const auto* label=DockLabels[measure.itemID-1];
        if(GetTextExtentPoint32W(dc,label,static_cast<int>(wcslen(label)),&size)){
            textWidth=(std::max)(textWidth,static_cast<int>(size.cx));
            textHeight=(std::max)(textHeight,static_cast<int>(size.cy));
        }
        if(saved)RestoreDC(dc,saved);
        ReleaseDC(hwnd,dc);
    }
    measure.itemWidth=static_cast<UINT>(textWidth+s.Px(60));
    measure.itemHeight=static_cast<UINT>((std::max)(s.Px(32),textHeight+s.Px(12)));
    return true;
}
bool DrawPinMenu(const PinMenuStyle& s,const DRAWITEMSTRUCT& draw){
    if(draw.CtlType!=ODT_MENU||draw.itemID<1||draw.itemID>kPinMenuSeparator||!draw.hDC)return false;
    HDC dc=draw.hDC;const RECT row=draw.rcItem;const auto& t=s.palette;
    const bool picked=(draw.itemState&ODS_SELECTED)!=0,checked=(draw.itemState&ODS_CHECKED)!=0;
    FillRect(dc,&row,s.background);
    if(draw.itemID==kPinMenuSeparator){
        const int y=(row.top+row.bottom)/2;
        const RECT rule{row.left+s.Px(10),y,row.right-s.Px(10),y+1};
        HBRUSH brush=CreateSolidBrush(MenuRule(s));
        if(brush){FillRect(dc,&rule,brush);DeleteObject(brush);}
        return true;
    }
    int saved=SaveDC(dc);if(!saved)return true;
    const Color ink=checked?t.accentHi:t.textDim;
    if(picked){
        RECT hilite{row.left+s.Px(3),row.top+s.Px(1),row.right-s.Px(3),row.bottom-s.Px(1)};
        HBRUSH fill=CreateSolidBrush(PinMenuStyle::Rgb(t.cardHi.Mix(t.accent,.12f)));
        if(fill){SelectObject(dc,fill);SelectObject(dc,GetStockObject(NULL_PEN));
            RoundRect(dc,hilite.left,hilite.top,hilite.right,hilite.bottom,s.Px(8),s.Px(8));
            RestoreDC(dc,saved);DeleteObject(fill);saved=SaveDC(dc);if(!saved)return true;}
    }
    if(s.font)SelectObject(dc,s.font);
    SetBkMode(dc,TRANSPARENT);SetTextColor(dc,PinMenuStyle::Rgb(t.text));
    RECT label{row.left+s.Px(36),row.top,row.right-s.Px(25),row.bottom};
    DrawTextW(dc,const_cast<wchar_t*>(DockLabels[draw.itemID-1]),-1,&label,DT_SINGLELINE|DT_VCENTER|DT_NOPREFIX|DT_END_ELLIPSIS);
    const int x=row.left+s.Px(18),y=(row.top+row.bottom)/2;
    auto line=[&](int ax,int ay,int bx,int by){MoveToEx(dc,x+s.Px(ax),y+s.Px(ay),nullptr);LineTo(dc,x+s.Px(bx),y+s.Px(by));};
    HPEN pen=CreatePen(PS_SOLID,(std::max)(1,s.Px(2)),PinMenuStyle::Rgb(ink));
    if(pen){
        SelectObject(dc,pen);SelectObject(dc,GetStockObject(NULL_BRUSH));
        if(draw.itemID==1){ // pin: fixed point and bar
            line(-5,-5,5,-5);line(-3,-5,-3,0);line(3,-5,3,0);line(-6,0,6,0);line(0,0,0,7);
        }else if(draw.itemID==2){line(5,-6,5,6);line(-6,0,2,0);line(-6,0,-2,-4);line(-6,0,-2,4);}
        else if(draw.itemID==3){line(-5,-6,-5,6);line(-2,0,6,0);line(6,0,2,-4);line(6,0,2,4);}
        else {line(-4,-4,4,4);line(-4,4,4,-4);}
        if(checked){const int cx=row.right-s.Px(13);MoveToEx(dc,cx-s.Px(5),y,nullptr);
            LineTo(dc,cx-s.Px(1),y+s.Px(4));LineTo(dc,cx+s.Px(6),y-s.Px(4));}
    }
    RestoreDC(dc,saved);if(pen)DeleteObject(pen);
    return true;
}
struct PinVisual {
    std::wstring title, info;
    int icon=0, progress=-1, ram=-1, completion=0;
    PinAppearance appearance{};
    uint64_t coverId=0;
    bool secondary=false, breakPhase=false, mediaTrack=false, mediaPrev=false, mediaNext=false, countdownEnding=false;
    bool operator==(const PinVisual&) const = default;
};
struct Pin {
    HWND handle = nullptr;
    Model *model = nullptr;
    int kind = 0;
    uint64_t coverId=0;
    ComPtr<IWICBitmapSource> cover;
    ComPtr<ID2D1DCRenderTarget> render;
    std::unique_ptr<Canvas> paintCanvas;
    ComPtr<ID2D1Bitmap> album;
    PinVisual lastPaint;
    bool validPaint=false;
    HDC cacheDC=nullptr;
    HBITMAP cacheBitmap=nullptr;
    HGDIOBJ cacheOld=nullptr;
    int cacheW=0,cacheH=0,cacheDpi=0;
    uint64_t rasterCount=0,blitCount=0;
    bool menuOpen=false,completionTimer=false;
    bool awaitingFirstPaint=false;int firstPaintAttempts=0;
    PinMenuStyle* menuStyle=nullptr; // stack-owned for the native modal menu lifetime
    double fadeAt=0;
    float fadeAlpha=1; // actually applied, not the animation's assumed start
    int regionL=-1,regionR=-1,regionW=-1,regionH=-1,regionDpi=-1;
    bool closing=false;
    int dock=0; // 0 pinned, 1 left edge, 2 right edge
    bool expanded=true, slide=false;
    double slideAt=0;
    anim::Spring dockMotion;
    int dockLo=0,dockHi=0;
    bool clipDuringSlide=true;
    RECT work{},monitorBounds{};
    HMONITOR dockMonitor=nullptr;
    int dockY=0, dockDpi=0;
    bool previewPending=false;
    POINT mouse{-1,-1};
};
std::array<Pin, 6> pins;
constexpr wchar_t ClassName[] = L"CoveFloatingTool";
constexpr int WidthDip = 284, HeightDip = 70;
constexpr int Art = 0, Countdown = 1, Study = 2, Stats = 3, Time = 4, Stopwatch = 5;
const wchar_t *titles[] = {L"Music", L"Timer", L"Focus", L"Performance", L"Clock", L"Stopwatch"};
void Shape(HWND h) {
    RECT r{};
    GetClientRect(h, &r);
    int d = MulDiv(27, GetDpiForWindow(h), 96);
    HRGN clip = CreateRoundRectRgn(0, 0, r.right + 1, r.bottom + 1, d, d);
    if (clip && !SetWindowRgn(h, clip, TRUE))
        DeleteObject(clip);
}
constexpr int EdgeDip=8;
double PinSeconds(){
    LARGE_INTEGER now{},frequency{};
    QueryPerformanceCounter(&now);QueryPerformanceFrequency(&frequency);
    return static_cast<double>(now.QuadPart)/static_cast<double>(frequency.QuadPart);
}
void FreePinCache(Pin& pin){
    if(pin.cacheDC&&pin.cacheOld)SelectObject(pin.cacheDC,pin.cacheOld);
    if(pin.cacheBitmap)DeleteObject(pin.cacheBitmap);
    if(pin.cacheDC)DeleteDC(pin.cacheDC);
    pin.cacheDC=nullptr;pin.cacheBitmap=nullptr;pin.cacheOld=nullptr;
    pin.cacheW=pin.cacheH=pin.cacheDpi=0;pin.validPaint=false;
}
bool PinCache(Pin& pin,HDC dc,int width,int height,int dpi){
    if(pin.cacheDC&&pin.cacheW==width&&pin.cacheH==height&&pin.cacheDpi==dpi)return true;
    FreePinCache(pin);
    if(width<=0||height<=0||width>2048||height>1024)return false;
    BITMAPINFO info{};info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth=width;info.bmiHeader.biHeight=-height;info.bmiHeader.biPlanes=1;info.bmiHeader.biBitCount=32;info.bmiHeader.biCompression=BI_RGB;
    void* bits=nullptr;pin.cacheDC=CreateCompatibleDC(dc);
    if(pin.cacheDC)pin.cacheBitmap=CreateDIBSection(pin.cacheDC,&info,DIB_RGB_COLORS,&bits,nullptr,0);
    if(!pin.cacheBitmap){FreePinCache(pin);return false;}
    pin.cacheOld=SelectObject(pin.cacheDC,pin.cacheBitmap);
    if(!pin.cacheOld||pin.cacheOld==HGDI_ERROR){pin.cacheOld=nullptr;FreePinCache(pin);return false;}
    pin.cacheW=width;pin.cacheH=height;pin.cacheDpi=dpi;
    return true;
}
int PinDpi(const Pin& pin){
    // The clipped portion can overlap a different-DPI neighbor. Only the
    // monitor owning the visible rail determines layout, raster and input.
    return pin.dock && pin.dockDpi ? pin.dockDpi : static_cast<int>(GetDpiForWindow(pin.handle));
}
std::wstring PlacementKey(int kind){return L"CovePinPlacement"+std::to_wstring(kind);}
void SavePlacement(const Pin& pin){
    RECT box{};MONITORINFO mi{sizeof(mi)};
    const auto monitor=pin.dock?pin.dockMonitor:MonitorFromWindow(pin.handle,MONITOR_DEFAULTTONEAREST);
    if(!GetWindowRect(pin.handle,&box)||!GetMonitorInfoW(monitor,&mi))return;
    const RECT& a=mi.rcWork;
    const auto id=sys::ScreenId(monitor);
    if(!ValidMonitorId(id))return;
    const int x=pin.dock? (pin.dock==1?0:PinUnits) : PinFraction(box.left,a.left,a.right,box.right-box.left);
    const PinPlacement saved{id,x,PinFraction(box.top,a.top,a.bottom,box.bottom-box.top)};
    sys::SaveText(PlacementKey(pin.kind).c_str(),saved.Encode());
}
HMONITOR PinMonitor(const PinPlacement& saved){
    if(!saved.monitor.empty())
        if(auto monitor=sys::FindScreenId(saved.monitor))return monitor;
    POINT pt{};GetCursorPos(&pt);
    return MonitorFromPoint(pt,MONITOR_DEFAULTTONEAREST);
}
int MonitorDpi(HMONITOR monitor,HWND h){
    UINT x=0,y=0;
    return SUCCEEDED(GetDpiForMonitor(monitor,MDT_EFFECTIVE_DPI,&x,&y))&&x ?
           static_cast<int>(x) : static_cast<int>(GetDpiForWindow(h));
}
void DockWork(Pin& pin){
    MONITORINFO mi{sizeof(mi)};
    if(!pin.dockMonitor||!GetMonitorInfoW(pin.dockMonitor,&mi)){
        pin.dockMonitor=MonitorFromWindow(pin.handle,MONITOR_DEFAULTTONEAREST);
        if(!GetMonitorInfoW(pin.dockMonitor,&mi))return;
    }
    pin.work=mi.rcWork;pin.monitorBounds=mi.rcMonitor;
    pin.dockDpi=MonitorDpi(pin.dockMonitor,pin.handle);
}
void DockRegion(Pin& pin,int x){
    HWND h=pin.handle;const int dpi=PinDpi(pin),w=MulDiv(WidthDip,dpi,96),height=MulDiv(HeightDip,dpi,96);
    auto l=std::clamp((int)pin.work.left-x,0,w),r=std::clamp((int)pin.work.right-x,0,w);
    if(l==pin.regionL&&r==pin.regionR&&w==pin.regionW&&height==pin.regionH&&dpi==pin.regionDpi)return;
    HRGN clip=CreateRectRgn(l,0,r,height);
    HRGN shape=CreateRoundRectRgn(0,0,w+1,height+1,MulDiv(27,dpi,96),MulDiv(27,dpi,96));
    if(clip&&shape)CombineRgn(clip,clip,shape,RGN_AND);
    if(shape)DeleteObject(shape);
    if(clip){
        if(SetWindowRgn(h,clip,FALSE)){pin.regionL=l;pin.regionR=r;pin.regionW=w;pin.regionH=height;pin.regionDpi=dpi;}
        else DeleteObject(clip);
    }
}
void DockFrame(Pin& pin,int x,bool finalFrame=false){
    HWND h=pin.handle;const int dpi=PinDpi(pin),w=MulDiv(WidthDip,dpi,96),height=MulDiv(HeightDip,dpi,96);
    RECT current{};GetWindowRect(h,&current);
    const bool sameSize=current.right-current.left==w&&current.bottom-current.top==height;
    UINT flags=SWP_NOACTIVATE|SWP_NOZORDER;
    if(sameSize)flags|=SWP_NOSIZE;
    // The full D2D cache is not the same as the window's layered backing:
    // previously clipped/off-screen pixels have never been copied there.
    // Repaint newly exposed strips synchronously, using the existing cache.
    SetWindowPos(h,nullptr,x,pin.dockY,w,height,flags);
    if(pin.clipDuringSlide||finalFrame||!sameSize)DockRegion(pin,x);
    if(IsWindowVisible(h))RedrawWindow(h,nullptr,nullptr,RDW_INVALIDATE|RDW_UPDATENOW|RDW_NOERASE);
    else InvalidateRect(h,nullptr,FALSE);
}
// Place directly on the selected edge, before the HWND is shown. Never
// start an entrance spring at the default free-floating position.
void PlaceDock(Pin& pin,HMONITOR monitor,int y,bool expanded){
    KillTimer(pin.handle,2);pin.slide=false;pin.expanded=expanded;
    pin.dockMonitor=monitor;DockWork(pin);
    const int dpi=PinDpi(pin),w=MulDiv(WidthDip,dpi,96),h=MulDiv(HeightDip,dpi,96);
    pin.dockY=std::clamp(y,(int)pin.work.top,std::max((int)pin.work.top,(int)pin.work.bottom-h));
    const auto edge=PinEdgeAt(pin.dock,pin.work.left,pin.work.right,w,MulDiv(EdgeDip,dpi,96));
    pin.regionL=-1;
    DockFrame(pin,expanded?edge.shown:edge.hidden,true);
}
void Reposition(Pin& pin){
    if(pin.closing||!IsWindowVisible(pin.handle))return;
    const auto saved=PinPlacement::Decode(sys::ReadText(PlacementKey(pin.kind).c_str()));
    if(saved.monitor.empty())return;
    const auto monitor=PinMonitor(saved);
    MONITORINFO mi{sizeof(mi)};
    if(!GetMonitorInfoW(monitor,&mi))return;
    const auto& a=mi.rcWork;
    const int dpi=MonitorDpi(monitor,pin.handle),w=MulDiv(WidthDip,dpi,96),h=MulDiv(HeightDip,dpi,96);
    const int y=PinCoordinate(saved.y,a.top,a.bottom,h);
    if(pin.dock)PlaceDock(pin,monitor,y,pin.expanded);
    else{
        SetWindowPos(pin.handle,nullptr,PinCoordinate(saved.x,a.left,a.right,w),y,w,h,SWP_NOACTIVATE|SWP_NOZORDER);
        Shape(pin.handle);
    }
}
void Slide(Pin& pin,bool show,bool preview=false){
    if(!pin.dock||pin.closing||pin.menuOpen)return;
    DockWork(pin);RECT r{};GetWindowRect(pin.handle,&r);
    int dpi=PinDpi(pin),w=MulDiv(WidthDip,dpi,96),h=MulDiv(HeightDip,dpi,96),rail=MulDiv(EdgeDip,dpi,96);
    pin.dockY=std::clamp((int)r.top,(int)pin.work.top,std::max((int)pin.work.top,(int)pin.work.bottom-h));
    const auto edge=PinEdgeAt(pin.dock,pin.work.left,pin.work.right,w,rail);
    const auto [shown,hidden]=edge;
    // A preview exposes one end of the card. Hover still opens it fully.
    const int goal=preview?edge.Preview(MulDiv(60,dpi,96)):show?shown:hidden;
    if(pin.slide&&pin.dockMotion.target==(float)goal)return;
    pin.dockLo=(std::min)({shown,hidden,(int)r.left});pin.dockHi=(std::max)({shown,hidden,(int)r.left});
    RECT outside=pin.dock==1?RECT{hidden,pin.dockY,pin.work.left,pin.dockY+h}:RECT{pin.work.right,pin.dockY,hidden+w,pin.dockY+h};
    const bool outsideScreen=pin.dock==1?pin.work.left<=pin.monitorBounds.left:pin.work.right>=pin.monitorBounds.right;
    pin.clipDuringSlide=!outsideScreen||MonitorFromRect(&outside,MONITOR_DEFAULTTONULL)!=nullptr;
    if(!pin.slide){pin.dockMotion={};pin.dockMotion.value=(float)r.left;pin.dockMotion.stiff=480.f;pin.dockMotion.damp=.96f;}
    pin.dockMotion.target=(float)goal;pin.expanded=show;pin.slideAt=PinSeconds();
    if(pin.model->InstantMotion()||goal==r.left||!SetTimer(pin.handle,2,15,nullptr)){
        pin.slide=false;KillTimer(pin.handle,2);pin.dockMotion.value=(float)goal;pin.dockMotion.vel=0;DockFrame(pin,goal,true);return;
    }
    if(!pin.clipDuringSlide){Shape(pin.handle);pin.regionL=-1;} // invisible portion is beyond all displays
    pin.slide=true;
}
void CancelPreview(Pin& pin){
    pin.previewPending=false;
    KillTimer(pin.handle,3);
}
void PinMode(Pin& pin,int mode){
    KillTimer(pin.handle,2);CancelPreview(pin);
    pin.slide=false;pin.dock=mode;pin.validPaint=false;pin.regionL=-1;
    if(mode)Slide(pin,false);
    else{
        DockWork(pin);RECT r{};GetWindowRect(pin.handle,&r);
        int w=r.right-r.left,h=r.bottom-r.top;
        int x=std::clamp((int)r.left,(int)pin.work.left,std::max((int)pin.work.left,(int)pin.work.right-w));
        int y=std::clamp((int)r.top,(int)pin.work.top,std::max((int)pin.work.top,(int)pin.work.bottom-h));
        pin.expanded=true;SetWindowPos(pin.handle,nullptr,x,y,w,h,SWP_NOACTIVATE|SWP_NOZORDER);Shape(pin.handle);pin.dockMonitor=nullptr;
    }
    SavePlacement(pin);
    std::wstring key=L"CovePinDock"+std::to_wstring(pin.kind);sys::SaveNum(key.c_str(),mode);
    InvalidateRect(pin.handle,nullptr,FALSE);
}
// Capture only visible content. WM_PAINT remains authoritative for exposure,
// interaction and settings; the periodic refresh skips identical visual state.
PinVisual Visual(const Pin& pin) {
    auto& m=*pin.model;int k=pin.kind;
    PinVisual v;
    v.title=titles[k];
    auto& title=v.title;auto& info=v.info;
    int& icon=v.icon;icon=glyph::Play;
    float progress = -1;
    switch (k) {
    case Art:
        v.mediaTrack=m.hasTrack;v.mediaPrev=m.hasTrack&&m.track.canPrev;v.mediaNext=m.hasTrack&&m.track.canNext;
        info = m.hasTrack ? m.track.DisplayTitle() : L"No active media";
        if (m.hasTrack)
            title = m.track.artist.empty() ? m.track.app : m.track.artist;
        if (m.hasTrack && m.track.playing)
            icon = glyph::Pause;
        progress=PinMediaRailProgress(m.hasTrack,m.track.duration>0,m.hasTrack&&m.track.duration>0?(float)m.track.Progress():0.f);
        break;
    case Countdown:
        info = m.timerOn ? fmt::Clock(std::ceil(m.TimerLeft())) : L"Start "+std::to_wstring(m.nowTimerMins)+L" min";
        if (m.timerOn) {
            progress = (float)m.TimerFrac();
            v.countdownEnding=finish::CountdownEnding(m.timerOn,m.timerPaused,m.TimerLeft(),m.TimerSeconds());
            if (!m.timerPaused)
                icon = glyph::Pause;
        } else {
            v.completion=PinCompletionLevel(m.timerCompletedAt,GetTickCount64(),m.InstantMotion());
            progress=v.completion?1.f:0.f;
            if(v.completion)info=L"Timer finished";
        }
        break;
    case Study:
        progress=0.f; // idle focus has no partial fill either
        info = m.focusOn ? fmt::Clock(std::ceil(m.FocusLeft())) : L"Start "+std::to_wstring(m.nowFocusMins)+L" / "+std::to_wstring(m.nowBreakMins);
        if (m.focusOn) {
            v.breakPhase=m.focusBreak;
            if (v.breakPhase)title=L"Break";
            progress = (float)m.FocusFrac();
            if (!m.focusPaused)
                icon = glyph::Pause;
        }
        break;
    case Stats: {
        icon = glyph::System;
        auto percent=[](float value){return QuantizePinMeter(value)<0?std::wstring(L"\u2014"):w::Pct(std::clamp(value,0.f,1.f));};
        info = L"CPU  " + percent(m.cpuHist.Last()) + L"     RAM  " + percent(m.ramHist.Last());
        progress = m.cpuHist.Last();
        break;
    }
    case Stopwatch:
        icon=m.swOn?glyph::Pause:glyph::Play;
        info=fmt::Clock(m.SwMs()/1000.0);
        break;
    default: {
        SYSTEMTIME st{};
        GetLocalTime(&st);
        wchar_t text[80] = {};
        GetTimeFormatW(LOCALE_USER_DEFAULT, TIME_NOSECONDS, &st, nullptr, text, 80);
        info = text;
        GetDateFormatW(LOCALE_USER_DEFAULT, 0, &st, L"dddd, MMM d", text, 80);
        title = text;
        icon = glyph::Schedule;
    }
    }
    v.progress=QuantizePinMeter(progress);
    if(k==Stats)v.ram=QuantizePinMeter(m.ramHist.Last());
    v.appearance=Appearance(m);
    v.secondary=(k==Art&&m.hasTrack)||(k==Countdown&&m.timerOn)||(k==Study&&m.focusOn)||(k==Stopwatch&&(m.swOn||m.swAccum));
    v.coverId=k==Art&&m.hasTrack?m.track.coverId:0;
    return v;
}
bool Paint(Pin &pin, HDC dc) {
    RECT r{};
    GetClientRect(pin.handle, &r);
    auto &m = *pin.model;
    int k = pin.kind;
    auto& rt=pin.render;
    const int dpiInt=PinDpi(pin);
    const float dpi=(float)dpiInt;
    const auto state=Visual(pin);
    const auto& appearance=state.appearance;
    Seed seed=theme::FromCol(Color::Rgb(static_cast<uint32_t>(appearance.accent)));
    seed.look=appearance.look;seed.bg=appearance.back;
    auto t=Theme::From(seed);
    auto fallback=[&]{
        HBRUSH brush=CreateSolidBrush(PinMenuStyle::Rgb(t.bg));
        if(brush){FillRect(dc,&r,brush);DeleteObject(brush);}
        return false;
    };
    const bool buffered=PinCache(pin,dc,r.right,r.bottom,dpiInt);
    auto blit=[&]{
        const bool copied=BitBlt(dc,0,0,r.right,r.bottom,pin.cacheDC,0,0,SRCCOPY)!=FALSE;
        if(copied)++pin.blitCount;
        return copied;
    };
    // Window motion usually only exposes more of the existing card. Blit the
    // complete pre-rendered surface, avoiding repeated text/cover rasterization.
    if(buffered&&pin.validPaint&&pin.lastPaint==state){
        return blit()||fallback();
    }
    if(!rt){
        pin.validPaint=false;
        auto prop=D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE,
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM,D2D1_ALPHA_MODE_IGNORE),dpi,dpi);
        if(FAILED(gfx::D2D()->CreateDCRenderTarget(&prop,&rt)))return fallback();
    }
    rt->SetDpi(dpi,dpi);
    if(FAILED(rt->BindDC(buffered?pin.cacheDC:dc,&r))){pin.validPaint=false;pin.paintCanvas.reset();pin.album.Reset();rt.Reset();return fallback();}
    rt->BeginDraw();
    if(!pin.paintCanvas)pin.paintCanvas=std::make_unique<Canvas>(rt.Get());
    auto& c=*pin.paintCanvas;c.NewFrame();
    Color phaseInk=t.accent,phaseHi=t.accentHi;
    if(state.breakPhase&&!appearance.contrast){
        Seed phase=theme::FromCol(Color::Rgb(BreakAccentRgb(static_cast<uint32_t>(appearance.accent))));
        phase.look=seed.look;phase.bg=seed.bg;
        const auto phaseTheme=Theme::From(phase);
        phaseInk=phaseTheme.accent;phaseHi=phaseTheme.accentHi;
    }
    if(state.countdownEnding&&!appearance.contrast){
        // Ordinary timers do not become warning alarms. A muted amber
        // accent in the last tenth (at most one minute), not a red flash.
        const auto amber=Color::Rgb(0xF2C66D);
        phaseInk=phaseInk.Mix(amber,.55f);phaseHi=phaseHi.Mix(amber,.55f);
    }
    const PinPanelLayout layout{static_cast<float>(WidthDip),pin.dock==1};
    rt->Clear(t.bg.D2D());
    const float done=state.completion/8.f;
    const Color completeInk=appearance.contrast?t.accentHi:Color::Rgb(0x80DDBB);
    c.Stroke(Rect(1,1,WidthDip-2.f,HeightDip-2.f),13,t.hairTop,1);
    if(done>0.f)c.Stroke(Rect(1,1,WidthDip-2.f,HeightDip-2.f),13,completeInk.Alpha(.65f*done),1.5f);
    c.Fill(Rect(layout.Left(8,2),15,2,40),1,phaseInk.Alpha(.8f));
    const auto& title=state.title;const auto& info=state.info;
    const int icon=state.icon;
    const float progress=state.progress<0?-1.f:(float)state.progress/128.f;
    if(k==Art&&pin.coverId!=state.coverId){
        pin.coverId=state.coverId;pin.cover.Reset();pin.album.Reset();
        const auto& bytes=m.track.cover;
        if(state.coverId&&bytes&&!bytes->empty())pin.cover=gfx::Decode(bytes->data(),bytes->size(),64);
    }
    const bool control=k==Art||k==Countdown||k==Study||k==Stopwatch;
    const bool secondary=state.secondary;
    bool picture=false;
    if(k==Art&&pin.cover&&m.hasTrack){
        if(!pin.album)rt->CreateBitmapFromWicBitmap(pin.cover.Get(),nullptr,&pin.album);
        if(pin.album){c.Image(pin.album.Get(),Rect(layout.Left(16,40),15,40,40),8);picture=true;}
    }
    if(!picture){
        c.Fill(Rect(layout.Left(16,40),15,40,40),10,phaseInk.Alpha(.13f));
        c.Icon(state.completion?glyph::Check:k==Art?glyph::Music:k==Countdown?glyph::Timer:k==Study?(state.breakPhase?glyph::Coffee:glyph::Eco):k==Stopwatch?glyph::Watch:icon,{layout.Center(36),35},20,state.completion?completeInk:phaseHi);
    }
    auto inkButton=[&](int g,float x,float y,bool primary,bool enabled=true,float size=24.f){
        auto region=Rect(x-size*.5f,y-size*.5f,size,size);
        bool hover=enabled&&pin.mouse.x>=region.left&&pin.mouse.x<region.right&&pin.mouse.y>=region.top&&pin.mouse.y<region.bottom;
        if(enabled&&(primary||hover))c.Fill(region,7,primary?t.accent.Alpha(hover?.29f:.16f):t.cardHi);
        c.Icon(g,{x,y},15,enabled?(primary?t.accentHi:t.textDim):t.textLow);
    };
    const float x=layout.TextLeft(k==Art,control),right=layout.TextRight(k==Art,control);
    c.Text(title,Rect(x,8,right-x,17),Weight::Regular,11,t.textDim);
    c.Text(info,Rect(x,25,right-x,25),Weight::Semi,k==Art||k==Stats?13.5f:18.f,t.text);
    if(k==Stats){
        const float barW=(right-x-8)/2;
        auto bar=[&](float at,float percent,Color col){
            c.Fill(Rect(at,55,barW,4),2,t.track);
            float fill=barW*std::clamp(percent,0.f,1.f);
            if(fill>.1f)c.Fill(Rect(at,55,fill,4),2,col);
        };
        bar(x,progress,t.accent);bar(x+barW+8,(float)state.ram/128.f,t.accentHi.Alpha(.7f));
    }else if(progress>=0||(k==Art&&state.mediaTrack)){
        c.Fill(Rect(x,55,right-x,3),1.5f,t.track);
        if(progress>.001f)c.Fill(Rect(x,55,(right-x)*std::clamp(progress,0.f,1.f),3),1.5f,state.completion?t.accent.Mix(completeInk,done):phaseInk);
    }
    if(k==Art){
        inkButton(glyph::Prev,PinMediaCenter(WidthDip,PinMediaAction::Previous,layout.mirrored),kPinMediaControlY,false,state.mediaPrev,kPinMediaButtonSize);
        inkButton(icon,PinMediaCenter(WidthDip,PinMediaAction::Toggle,layout.mirrored),kPinMediaControlY,true,state.mediaTrack,kPinMediaButtonSize);
        inkButton(glyph::Next,PinMediaCenter(WidthDip,PinMediaAction::Next,layout.mirrored),kPinMediaControlY,false,state.mediaNext,kPinMediaButtonSize);
    }else if(control){
        inkButton(icon,layout.Center(WidthDip-68.f),35,true);
        if(secondary)inkButton(k==Stopwatch?glyph::Restart:glyph::Stop,layout.Center(WidthDip-39.f),35,false);
    }
    inkButton(glyph::Window,layout.Center(WidthDip-36.f),12,pin.dock!=0);
    inkButton(glyph::Close,layout.Center(WidthDip-12.f),12,false);
    if(pin.dock){
        const float xEdge=pin.dock==1?WidthDip-EdgeDip+2.f:2.f;
        const auto rail=BuildPinRail(HeightDip,k==Stats,state.progress,state.ram);
        for(int i=0;i<rail.count;++i){
            const auto& lane=rail.segments[i];
            const Color ink=k==Stats?(i==0?t.accent:t.accentHi.Alpha(.7f)):
                (state.completion?t.accentHi.Mix(completeInk,done):phaseHi);
            c.Fill(Rect(xEdge,lane.top,EdgeDip-4.f,lane.height),2,t.track);
            if(lane.fillHeight>.001f)
                c.Fill(Rect(xEdge,lane.fillTop,EdgeDip-4.f,lane.fillHeight),k==Stats?std::min(2.f,lane.fillHeight/2.f):2.f,ink);
        }
    }
    HRESULT hr=rt->EndDraw();
    if(FAILED(hr)){pin.validPaint=false;pin.paintCanvas.reset();pin.album.Reset();rt.Reset();return fallback();}
    pin.lastPaint=state;pin.validPaint=true;++pin.rasterCount;
    return !buffered||blit()||fallback();
}
void RevealPinAfterPaint(Pin& pin){
    if(!pin.awaitingFirstPaint)return;
    pin.awaitingFirstPaint=false;pin.firstPaintAttempts=0;
    KillTimer(pin.handle,1);
    // A successful full raster and blit has reached the HWND. Let DWM
    // consume it while alpha is zero before showing even an instant pin.
    DwmFlush();
    const bool animate=!pin.model->InstantMotion();
    pin.fadeAlpha=0.f;pin.fadeAt=PinSeconds();
    if(!animate||!SetTimer(pin.handle,1,16,nullptr)){
        pin.fadeAlpha=1.f;SetLayeredWindowAttributes(pin.handle,0,255,LWA_ALPHA);
    }
    if(pin.dock&&animate)pin.previewPending=SetTimer(pin.handle,3,200,nullptr)!=0;
}
LRESULT CALLBACK Proc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    auto *item = reinterpret_cast<Pin *>(GetWindowLongPtrW(h, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        item = static_cast<Pin *>(reinterpret_cast<CREATESTRUCTW *>(lp)->lpCreateParams);
        item->handle = h;
        SetWindowLongPtrW(h, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(item));
    }
    if (item)
        switch (msg) {
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC dc = BeginPaint(h, &ps);
            const bool painted=Paint(*item,dc);
            EndPaint(h,&ps);
            if(item->awaitingFirstPaint&&painted)RevealPinAfterPaint(*item);
            return 0;
        }
        case WM_ERASEBKGND:
            return 1;
        case WM_MEASUREITEM:
            if(item->menuStyle&&lp&&MeasurePinMenu(*item->menuStyle,h,*reinterpret_cast<MEASUREITEMSTRUCT*>(lp)))return TRUE;
            break;
        case WM_DRAWITEM:
            if(item->menuStyle&&lp&&DrawPinMenu(*item->menuStyle,*reinterpret_cast<DRAWITEMSTRUCT*>(lp)))return TRUE;
            break;
        case WM_EXITSIZEMOVE:
            if(!item->dock)SavePlacement(*item);
            break;
        case WM_DISPLAYCHANGE:
            sys::ForgetScreenIds();
            Reposition(*item);
            break;
        case WM_SETTINGCHANGE:
            if(wp==SPI_SETWORKAREA)Reposition(*item);
            break;
        case WM_DPICHANGED: {
            // Moving the hidden part across a seam is not a monitor change.
            if(item->dock){
                if(MonitorDpi(item->dockMonitor,h)!=item->dockDpi)Reposition(*item);
                return 0;
            }
            auto *r = reinterpret_cast<RECT *>(lp);
            SetWindowPos(h, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOACTIVATE | SWP_NOZORDER);
            item->regionL=-1;
            Shape(h);
            InvalidateRect(h, nullptr, FALSE);
            return 0;
        }
        case WM_MOUSEMOVE:{
            const POINT next{MulDiv(GET_X_LPARAM(lp),96,PinDpi(*item)),MulDiv(GET_Y_LPARAM(lp),96,PinDpi(*item))};
            auto hoverZone=[&](POINT p){
                const int k=item->kind;
                const bool control=k==Countdown||k==Study||k==Stopwatch;
                return PinControlHit({static_cast<float>(WidthDip),item->dock==1},
                    static_cast<float>(p.x),static_cast<float>(p.y),k==Art,control,item->lastPaint.secondary);
            };
            bool changed=hoverZone(next)!=hoverZone(item->mouse);
            item->mouse=next;
            TRACKMOUSEEVENT track{sizeof(track),TME_LEAVE,h,0};TrackMouseEvent(&track);
            CancelPreview(*item);
            if(item->dock&&!item->expanded)Slide(*item,true);
            if(changed){item->validPaint=false;InvalidateRect(h,nullptr,FALSE);}
            return 0;
        }
        case WM_MOUSELEAVE:
            item->mouse={-1,-1};item->validPaint=false;
            if(item->dock&&item->expanded&&!item->menuOpen)SetTimer(h,3,450,nullptr);
            InvalidateRect(h,nullptr,FALSE);return 0;
        case WM_RBUTTONUP:{
            if(item->closing)return 0;
            CancelPreview(*item);
            HMENU menu=CreatePopupMenu();
            if(!menu)return 0;
            if(!PopulatePinMenu(menu,item->dock)){DestroyMenu(menu);return 0;}
            std::unique_ptr<PinMenuStyle> style;
            BOOL screenReader=FALSE;
            SystemParametersInfoW(SPI_GETSCREENREADER,0,&screenReader,0);
            if(UseThemedPinMenu(*item->model,screenReader!=FALSE)){
                style=std::make_unique<PinMenuStyle>(*item->model,h);
                if(!StylePinMenu(menu,*style)){
                    // Don't expose partially converted rows if a platform
                    // refuses owner draw; rebuild the original native menu.
                    DestroyMenu(menu);style.reset();menu=CreatePopupMenu();
                    if(!menu)return 0;
                    if(!PopulatePinMenu(menu,item->dock)){DestroyMenu(menu);return 0;}
                }
            }
            item->menuStyle=style.get();
            POINT pt{};GetCursorPos(&pt);
            item->menuOpen=true;
            int action=0;
            {
                PinMenuCorners corners(style.get());
                const UINT flags=TPM_RETURNCMD|TPM_RIGHTBUTTON|(item->model->InstantMotion()?TPM_NOANIMATION:0u);
                action=TrackPopupMenu(menu,flags,pt.x,pt.y,0,h,nullptr);
            }
            item->menuOpen=false;item->menuStyle=nullptr;
            CancelPreview(*item);
            DestroyMenu(menu);
            if(action>=1&&action<=3)PinMode(*item,action-1);
            else if(action==4)DestroyWindow(h);
            else if(item->dock)SetTimer(h,3,450,nullptr);
            return 0;
        }
        case WM_TIMER:{
            if(wp==4){
                if(!Visual(*item).completion){KillTimer(h,4);item->completionTimer=false;}
                InvalidateRect(h,nullptr,FALSE);
                return 0;
            }
            if(wp==3){
                const bool preview=item->previewPending;
                CancelPreview(*item); // timer 3 is one-shot, including ordinary leave
                if(!item->dock||item->menuOpen||item->closing)return 0;
                if(preview){
                    if(!item->model->InstantMotion()&&SetTimer(h,3,1200,nullptr))Slide(*item,false,true);
                    return 0;
                }
                POINT pt{};
                if(GetCursorPos(&pt)&&PtInRect(&item->work,pt)&&WindowFromPoint(pt)==h){
                    if(!item->expanded)Slide(*item,true);
                    TRACKMOUSEEVENT track{sizeof(track),TME_LEAVE,h,0};TrackMouseEvent(&track);
                }else Slide(*item,false);
                return 0;
            }
            if(wp==2){
                if(!item->slide||!item->dock||item->closing){KillTimer(h,2);item->slide=false;return 0;}
                const double time=PinSeconds();
                const float dt=std::clamp((float)(time-item->slideAt),0.f,.033f);
                item->slideAt=time;
                auto& motion=item->dockMotion;
                motion.stiff=480.f*item->model->motionSpring/100.f;
                const bool instant=item->model->InstantMotion();
                if(instant){motion.value=motion.target;motion.vel=0;}
                const bool moving=!instant&&anim::StepPin(motion,dt,item->model->motionSpeed/100.f,PinDpi(*item)/96.f,(float)item->dockLo,(float)item->dockHi);
                const int x=(int)std::lround(motion.value);
                RECT box{};GetWindowRect(h,&box);
                if(x!=box.left||!moving)DockFrame(*item,x,!moving);
                if(!moving){KillTimer(h,2);item->slide=false;}
                return 0;
            }
            if(wp!=1)break;
            if(item->awaitingFirstPaint){
                if(++item->firstPaintAttempts>4){
                    item->model->coveMessage=L"Could not paint floating widget";
                    DestroyWindow(h);return 0;
                }
                RedrawWindow(h,nullptr,nullptr,RDW_INVALIDATE|RDW_UPDATENOW|RDW_NOERASE);
                return 0;
            }
            const double now=PinSeconds();
            const float dt=(float)std::max(0.,now-item->fadeAt);
            item->fadeAt=now;
            if(item->model->InstantMotion())item->fadeAlpha=item->closing?0.f:1.f;
            const bool moving=anim::StepOpacity(item->fadeAlpha,!item->closing,dt);
            SetLayeredWindowAttributes(h,0,(BYTE)std::lround(255*item->fadeAlpha),LWA_ALPHA);
            if(!moving){KillTimer(h,1);if(item->closing)DestroyWindow(h);}
            return 0;
        }
        case WM_LBUTTONDOWN: {
            if(item->closing)return 0;
            if(item->dock&&!item->expanded){CancelPreview(*item);Slide(*item,true);return 0;}
            int x=MulDiv(GET_X_LPARAM(lp),96,PinDpi(*item));
            int y=MulDiv(GET_Y_LPARAM(lp),96,PinDpi(*item));
            auto& m=*item->model;int k=item->kind;
            const bool media=k==Art,control=k==Countdown||k==Study||k==Stopwatch;
            const bool secondary=(k==Countdown&&m.timerOn)||(k==Study&&m.focusOn)||(k==Stopwatch&&(m.swOn||m.swAccum));
            const PinPanelLayout layout{static_cast<float>(WidthDip),item->dock==1};
            const auto button=PinControlHit(layout,static_cast<float>(x),static_cast<float>(y),media,control,secondary);
            if(button==PinAction::Close){
                if(m.reduceMotion||m.coveMotion==2)DestroyWindow(h);
                else{item->closing=true;item->fadeAt=PinSeconds();SetTimer(h,1,16,nullptr);}
                return 0;
            }
            if(button==PinAction::Dock){
                if(item->dock)PinMode(*item,0);
                else{
                    RECT box{};GetWindowRect(h,&box);DockWork(*item);
                    PinMode(*item,box.left+box.right<item->work.left+item->work.right?1:2);
                }
                return 0;
            }
            if(k==Art){
                const auto action=PinMediaHit(WidthDip,static_cast<float>(x),static_cast<float>(y),layout.mirrored);
                if(action!=PinMediaAction::None){DispatchPinMedia(m.media,action,m.hasTrack,m.track.canPrev,m.track.canNext);InvalidateRect(h,nullptr,FALSE);return 0;}
            }
            if(control&&button==PinAction::Toggle){
                if(k==Countdown){if(m.timerOn)m.TimerPause(!m.timerPaused);else m.StartTimer(m.nowTimerMins*60);}
                else if(k==Study){if(m.focusOn)m.FocusPause(!m.focusPaused);else m.StartFocus(m.nowFocusMins,m.nowBreakMins);}
                else if(k==Stopwatch)m.SwToggle();
                InvalidateRect(h,nullptr,FALSE);return 0;
            }
            if(control&&button==PinAction::Secondary){
                if(k==Countdown&&m.timerOn)m.StopTimer();
                else if(k==Study&&m.focusOn)m.StopFocus();
                else if(k==Stopwatch)m.SwReset();
                InvalidateRect(h,nullptr,FALSE);return 0;
            }
            if(item->dock)return 0; // docked widgets keep their edge; pin to move freely
            POINT pt={GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};
            ClientToScreen(h,&pt);
            SendMessageW(h,WM_NCLBUTTONDOWN,HTCAPTION,MAKELPARAM(pt.x,pt.y));return 0;
        }
        case WM_NCDESTROY:
            CancelPreview(*item);item->dockDpi=0;item->mouse={-1,-1};
            FreePinCache(*item);
            item->handle = nullptr;item->awaitingFirstPaint=false;item->firstPaintAttempts=0;
            item->model = nullptr;item->validPaint=false;item->lastPaint={};item->paintCanvas.reset();item->album.Reset();item->render.Reset();item->cover.Reset();item->coverId=0;item->menuOpen=false;item->completionTimer=false;item->closing=false;item->dock=0;item->slide=false;item->expanded=true;item->dockMonitor=nullptr;
            SetWindowLongPtrW(h, GWLP_USERDATA, 0);
            break;
        }
    return DefWindowProcW(h, msg, wp, lp);
}
} // namespace
bool PinMenuForCheck(Model& model){
    HWND hwnd=pins[Countdown].handle;if(!hwnd)return false;
    // Test actual selection policy with the default enabled accessibility
    // setting, not just the painter that previously passed in isolation.
    const int priorReader=model.a11yReader;model.a11yReader=1;
    const bool policy=UseThemedPinMenu(model,false)==!model.HighContrast()&&!UseThemedPinMenu(model,true);
    model.a11yReader=priorReader;if(!policy)return false;
    PinMenuStyle style(model,hwnd);HMENU menu=CreatePopupMenu();
    if(!menu)return false;
    bool ok=PopulatePinMenu(menu,2)&&StylePinMenu(menu,style);
    HDC screenDc=GetDC(hwnd);HDC dc=screenDc?CreateCompatibleDC(screenDc):nullptr;
    HBITMAP bitmap=dc?CreateCompatibleBitmap(screenDc,style.Px(350),style.Px(64)):nullptr;
    if(screenDc)ReleaseDC(hwnd,screenDc);
    HGDIOBJ old=bitmap?SelectObject(dc,bitmap):nullptr;
    if(!old||old==HGDI_ERROR)ok=false;
    for(UINT id=1;id<=4&&ok;++id){
        MENUITEMINFOW info{sizeof(info)};info.fMask=MIIM_FTYPE|MIIM_STATE|MIIM_DATA;
        ok=GetMenuItemInfoW(menu,id,FALSE,&info)&&(info.fType&MFT_OWNERDRAW)&&
            ((info.fState&MFS_CHECKED)!=0)==(id==3)&&info.dwItemData==reinterpret_cast<ULONG_PTR>(&style.names[id-1]);
        const auto& name=style.names[id-1];
        ok=ok&&name.dwMSAASignature==MSAA_MENU_SIG&&name.pszWText&&std::wstring(name.pszWText)==DockLabels[id-1];
        MEASUREITEMSTRUCT measure{};measure.CtlType=ODT_MENU;measure.itemID=id;
        ok=ok&&MeasurePinMenu(style,hwnd,measure)&&measure.itemHeight>=static_cast<UINT>(style.Px(32));
        DRAWITEMSTRUCT draw{};draw.CtlType=ODT_MENU;draw.itemID=id;draw.hDC=dc;
        draw.rcItem={0,0,style.Px(350),style.Px(64)};if(id==3)draw.itemState=ODS_CHECKED|ODS_SELECTED;
        ok=ok&&DrawPinMenu(style,draw)&&GetPixel(dc,0,0)==PinMenuStyle::Rgb(style.palette.bg);
    }
    if(ok){
        MENUITEMINFOW sep{sizeof(sep)};sep.fMask=MIIM_FTYPE|MIIM_STATE;
        MEASUREITEMSTRUCT measure{};measure.CtlType=ODT_MENU;measure.itemID=kPinMenuSeparator;
        DRAWITEMSTRUCT item{};item.CtlType=ODT_MENU;item.itemID=kPinMenuSeparator;item.hDC=dc;
        item.rcItem={0,0,style.Px(350),style.Px(12)};
        ok=GetMenuItemInfoW(menu,kPinMenuSeparator,FALSE,&sep)&&(sep.fType&MFT_OWNERDRAW)&&
            (sep.fState&MFS_DISABLED)&&MeasurePinMenu(style,hwnd,measure)&&
            measure.itemHeight==static_cast<UINT>(style.Px(12))&&DrawPinMenu(style,item)&&
            GetPixel(dc,style.Px(175),style.Px(12)/2)==MenuRule(style)&&
            GetPixel(dc,0,style.Px(12)/2)==PinMenuStyle::Rgb(style.palette.bg);
        const RECT edgeBounds{0,0,style.Px(350),style.Px(64)},edgeClient{2,2,edgeBounds.right-2,edgeBounds.bottom-2};
        FillRect(dc,&edgeBounds,reinterpret_cast<HBRUSH>(GetStockObject(WHITE_BRUSH)));
        ok=ok&&PaintPinMenuFrame(dc,edgeBounds,edgeClient,style)&&
            GetPixel(dc,edgeBounds.right/2,0)==MenuRule(style)&&
            GetPixel(dc,0,edgeBounds.bottom/2)==MenuRule(style);
    }
    if(old&&old!=HGDI_ERROR)SelectObject(dc,old);
    if(bitmap)DeleteObject(bitmap);if(dc)DeleteDC(dc);DestroyMenu(menu);
    HWND rounded=CreateWindowExW(WS_EX_TOOLWINDOW,L"STATIC",L"",WS_POPUP,0,0,style.Px(220),style.Px(120),nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    HRGN region=CreateRectRgn(0,0,0,0);
    ok=ok&&rounded&&region&&RoundPinMenuWindow(rounded,style.Px(kPinMenuRadius))&&
        GetWindowRgn(rounded,region)!=ERROR&&!PtInRegion(region,0,0)&&
        !PtInRegion(region,style.Px(220)-1,0)&&PtInRegion(region,style.Px(110),style.Px(60))&&
        PtInRegion(region,style.Px(110),1);
    if(region)DeleteObject(region);
    if(rounded)DestroyWindow(rounded);
    return ok;
}
bool PinStartupForCheck(int kind){
    if(kind<0||kind>=static_cast<int>(pins.size()))return false;
    auto& pin=pins[static_cast<size_t>(kind)];
    BYTE alpha=0;DWORD flags=0;
    if(!pin.handle||!GetLayeredWindowAttributes(pin.handle,nullptr,&alpha,&flags)||
       !(flags&LWA_ALPHA)||pin.awaitingFirstPaint||!pin.validPaint||!pin.cacheDC||!pin.blitCount)return false;
    if(pin.model->InstantMotion()&&alpha!=255)return false;
    if(pin.dock){
        // Exercise actual partial reveal through the same DockFrame path.
        RECT prior{};if(!GetWindowRect(pin.handle,&prior))return false;
        const int dpi=PinDpi(pin),width=MulDiv(WidthDip,dpi,96);
        const auto edge=PinEdgeAt(pin.dock,pin.work.left,pin.work.right,width,MulDiv(EdgeDip,dpi,96));
        const auto before=pin.blitCount;
        DockFrame(pin,edge.Preview(MulDiv(60,dpi,96)),true);
        const bool copied=pin.blitCount>before&&pin.validPaint;
        DockFrame(pin,prior.left,true);
        return copied;
    }
    return true;
}
bool PinBreakForCheck(){return pins[Study].handle&&Visual(pins[Study]).breakPhase;}
int PinProgressForCheck(int kind){return kind>=0&&kind<(int)pins.size()&&pins[kind].handle?Visual(pins[kind]).progress:-1;}
// Native verification reads the actual cached D2D raster of each live rail lane.
uint32_t PinRailPixelForCheck(int kind,bool lower){
    if(kind<0||kind>=(int)pins.size())return CLR_INVALID;
    const auto& pin=pins[kind];
    if(!pin.handle||!pin.dock||!pin.validPaint||!pin.cacheDC)return CLR_INVALID;
    const auto rail=BuildPinRail(HeightDip,kind==Stats,pin.lastPaint.progress,pin.lastPaint.ram);
    if(lower&&rail.count<2)return CLR_INVALID;
    const auto& lane=rail.segments[lower?1:0];
    const int x=pin.dock==1?WidthDip-EdgeDip+4:4;
    const int y=static_cast<int>(lane.top+lane.height/2.f);
    return GetPixel(pin.cacheDC,MulDiv(x,pin.cacheDpi,96),MulDiv(y,pin.cacheDpi,96));
}
uint64_t PinRasterCount(int kind){return kind>=0&&kind<(int)pins.size()?pins[kind].rasterCount:0;}
bool HasPin(int kind) { return kind >= 0 && kind < (int)pins.size() && pins[kind].handle && !pins[kind].closing; }
void TogglePin(Model &m, int kind) {
    if (kind < 0 || kind >= (int)pins.size())
        return;
    auto &pin = pins[kind];
    if(pin.handle){
        if(pin.awaitingFirstPaint){DestroyWindow(pin.handle);return;}
        if(pin.closing){
            pin.closing=false;pin.fadeAt=PinSeconds();SetTimer(pin.handle,1,16,nullptr);
            // A close may have interrupted a slide or consumed its timeout.
            if(pin.dock&&!pin.previewPending)SetTimer(pin.handle,3,450,nullptr);
            return;
        }
        if(m.reduceMotion||m.coveMotion==2)DestroyWindow(pin.handle);
        else{pin.closing=true;pin.fadeAt=PinSeconds();SetTimer(pin.handle,1,16,nullptr);}
        return;
    }
    WNDCLASSW wc{};
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpfnWndProc = Proc;
    wc.lpszClassName = ClassName;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    RegisterClassW(&wc);
    pin.kind = kind;
    pin.model = &m;pin.validPaint=false;
    const auto saved=PinPlacement::Decode(sys::ReadText(PlacementKey(kind).c_str()));
    const auto monitor=PinMonitor(saved);
    const std::wstring key=L"CovePinDock"+std::to_wstring(kind);
    // A first opening starts on the right. A saved zero is an explicit
    // always-visible pin, so never give it an auto-hide timer.
    const int savedDock=std::clamp(sys::ReadNum(key.c_str(),2),0,2);
    MONITORINFO mon{sizeof(mon)};
    if(!GetMonitorInfoW(monitor,&mon)){pin.model=nullptr;return;}
    RECT a = mon.rcWork;
    HWND h = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_TOPMOST | WS_EX_LAYERED, ClassName, titles[kind], WS_POPUP, a.left,
                             a.top, 1, 1, nullptr, nullptr, wc.hInstance, &pin);
    if (!h) {
        m.coveMessage = L"Could not create floating window";
        return;
    }
    app_icon::ApplyWindow(h);
    pin.awaitingFirstPaint=true;pin.firstPaintAttempts=0;pin.fadeAlpha=0.f;
    if(!SetLayeredWindowAttributes(h,0,0,LWA_ALPHA)){
        m.coveMessage=L"Could not prepare floating window";DestroyWindow(h);return;
    }
    int dpi = GetDpiForWindow(h), w = MulDiv(WidthDip, dpi, 96), height = MulDiv(HeightDip, dpi, 96);
    int slot = 0;
    for (auto &other : pins)
        if (other.handle && other.handle != h)
            ++slot;
    int x = std::max(a.left, a.right - w - 20), y = std::max(a.top, a.bottom - 22 - height - slot * (height + 10));
    if(savedDock)x=PinEdgeAt(savedDock,a.left,a.right,w,MulDiv(EdgeDip,dpi,96)).shown;
    if(!saved.monitor.empty()){
        x=PinCoordinate(saved.x,a.left,a.right,w);
        y=PinCoordinate(saved.y,a.top,a.bottom,height);
    }
    for (int pass = 0; saved.monitor.empty() && pass < 5; pass++) {
        bool collide = false;
        for (auto &other : pins)
            if (other.handle && other.handle != h) {
                RECT box{};
                GetWindowRect(other.handle, &box);
                if (box.left < x + w && box.right > x && box.top < y + height && box.bottom > y)
                    collide = true;
            }
        if (!collide)
            break;
        y -= height + 10;
        if (y < a.top)
            y = a.bottom - 22 - height;
    }
    pin.dock=savedDock;
    pin.regionL=-1;
    if(savedDock)PlaceDock(pin,monitor,y,false);
    else{
        SetWindowPos(h,HWND_TOPMOST,x,y,w,height,SWP_NOACTIVATE);
        Shape(h);
    }
    // Never overwrite an unplugged monitor's anchor with its fallback.
    if(saved.monitor.empty())SavePlacement(pin);
    BOOL noTransition=TRUE;
    DwmSetWindowAttribute(h,DWMWA_TRANSITIONS_FORCEDISABLED,&noTransition,sizeof(noTransition));
    ShowWindow(h,SW_SHOWNOACTIVATE); // still zero-alpha, never expose a system default surface
    RedrawWindow(h,nullptr,nullptr,RDW_INVALIDATE|RDW_UPDATENOW|RDW_NOERASE);
    if(pin.awaitingFirstPaint&&!SetTimer(h,1,30,nullptr)){
        m.coveMessage=L"Could not paint floating widget";DestroyWindow(h);
    }
}
bool PinsNeedMeters() { return HasPin(Stats); }
void SyncPinAppearance(const Model& model) {
    // The drawer may synchronize appearance every frame. Compare the cheap
    // palette key only, not Visual(), which formats media/title/clock/timer text.
    const auto appearance=Appearance(model);
    for(auto& pin:pins)
        if(pin.handle&&pin.model==&model&&!pin.closing&&
           (!pin.validPaint||pin.lastPaint.appearance!=appearance)&&
           !GetUpdateRect(pin.handle,nullptr,FALSE))
            InvalidateRect(pin.handle,nullptr,FALSE);
}
void UpdatePins(bool close) {
    for (auto &pin : pins)
        if (pin.handle) {
            if (close)
                DestroyWindow(pin.handle);
            else if(!pin.closing){
                const auto state=Visual(pin);
                const bool animateCompletion=state.completion&&(!pin.dock||pin.expanded);
                if(animateCompletion&&!pin.completionTimer){
                    pin.completionTimer=SetTimer(pin.handle,4,pin.model->InstantMotion()?static_cast<UINT>(kPinCompletionMs):80,nullptr)!=0;
                }else if(!animateCompletion&&pin.completionTimer){
                    KillTimer(pin.handle,4);pin.completionTimer=false;
                }
                if(!pin.validPaint||state!=pin.lastPaint)InvalidateRect(pin.handle,nullptr,FALSE);
            }
        }
}
} // namespace cove
