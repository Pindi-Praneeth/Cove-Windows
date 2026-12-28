#pragma once
#include <windows.h>
#include "app_icon_policy.h"
#include <vector>
#include <cwchar>
#include <initializer_list>

namespace app_icon {
// Process-owned handles shared by Cove HWNDs. WM_SETICON and class icons
// borrow these handles; retain both choices until process exit, not until
// a window switches. At most the smallIcon/large sizes for encountered DPIs.
struct IconCache {
    struct Item {int resource,width,height;HICON handle;};
    std::vector<Item> icons;
    ~IconCache(){for(const auto& item:icons)DestroyIcon(item.handle);}
    HICON Get(int resource,int width,int height){
        for(const auto& item:icons)
            if(item.resource==resource&&item.width==width&&item.height==height)return item.handle;
        auto icon=static_cast<HICON>(LoadImageW(GetModuleHandleW(nullptr),
            MAKEINTRESOURCEW(resource),IMAGE_ICON,width,height,LR_DEFAULTCOLOR));
        if(icon)icons.push_back({resource,width,height,icon});
        return icon;
    }
};
inline IconCache& Cache(){static IconCache cache;return cache;}
inline int preferred=kBlack; // UI thread only
inline int Preferred(){return preferred;}
inline HICON WindowIcon(HWND hwnd,bool smallIcon){
    UINT dpi=GetDpiForWindow(hwnd);if(!dpi)dpi=96;
    const int w=GetSystemMetricsForDpi(smallIcon?SM_CXSMICON:SM_CXICON,dpi);
    const int h=GetSystemMetricsForDpi(smallIcon?SM_CYSMICON:SM_CYICON,dpi);
    auto icon=Cache().Get(AppResource(preferred),w,h);
    return icon?icon:Cache().Get(IDI_COVE_APP_BLACK,w,h);
}
inline void ApplyWindow(HWND hwnd){
    if(!hwnd)return;
    // Class icons seed any later windows of an already registered class.
    // Individual WM_SETICON calls update existing windows immediately.
    if(auto big=WindowIcon(hwnd,false)){
        SetClassLongPtrW(hwnd,GCLP_HICON,reinterpret_cast<LONG_PTR>(big));
        SendMessageW(hwnd,WM_SETICON,ICON_BIG,reinterpret_cast<LPARAM>(big));
    }
    if(auto smallIcon=WindowIcon(hwnd,true)){
        SetClassLongPtrW(hwnd,GCLP_HICONSM,reinterpret_cast<LONG_PTR>(smallIcon));
        SendMessageW(hwnd,WM_SETICON,ICON_SMALL,reinterpret_cast<LPARAM>(smallIcon));
    }
}
inline BOOL CALLBACK RefreshWindow(HWND hwnd,LPARAM){
    wchar_t cls[64]{};
    if(GetClassNameW(hwnd,cls,64)){
        // EnumThreadWindows is scoped to Cove's UI thread, and the allowlist
        // excludes native file pickers, transient strips, and hidden capture hooks.
        for(const wchar_t* name:{L"CoveHost",L"CovePreviewCheckHost",L"CoveDrawer",L"CoveDeskPill",
             L"CoveStage",L"CoveShotEditor",L"CoveClipStudio",L"CoveBoard",L"CoveFloatingTool"})
            if(!std::wcscmp(cls,name)){ApplyWindow(hwnd);break;}
    }
    return TRUE;
}
inline void RefreshExisting(){EnumThreadWindows(GetCurrentThreadId(),RefreshWindow,0);}
inline void SetChoice(int choice){
    choice=Choice(choice);
    if(preferred==choice)return;
    preferred=choice;
    RefreshExisting();
}
inline bool TaskbarLight(){
    DWORD light=0,size=sizeof(light);
    HIGHCONTRASTW contrast{sizeof(contrast)};
    if(SystemParametersInfoW(SPI_GETHIGHCONTRAST,sizeof(contrast),&contrast,0)&&(contrast.dwFlags&HCF_HIGHCONTRASTON)){
        // High-contrast themes can override the ordinary taskbar palette.
        const COLORREF background=GetSysColor(COLOR_WINDOW);
        return 299*GetRValue(background)+587*GetGValue(background)+114*GetBValue(background)>=128000;
    }
    return RegGetValueW(HKEY_CURRENT_USER,
        L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
        L"SystemUsesLightTheme",RRF_RT_REG_DWORD,nullptr,&light,&size)==ERROR_SUCCESS&&light==1;
}
}
