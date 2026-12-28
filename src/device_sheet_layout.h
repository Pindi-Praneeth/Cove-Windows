#pragma once
#include <algorithm>

namespace cove {
struct DeviceRect { float x,y,w,h; };
inline bool DeviceRectsOverlap(DeviceRect a,DeviceRect b,float gap=0.f){
    return a.x < b.x+b.w+gap && b.x < a.x+a.w+gap && a.y < b.y+b.h+gap && b.y < a.y+a.h+gap;
}
// Header and controls consume only the height needed; the visualization gets
// the entire remaining width, rather than a decorative 236 DIP hero column.
enum class BtListButtonVisibility{Hidden,Partial,Full};
inline BtListButtonVisibility BtListButton(float top,float bottom,float viewTop,float viewBottom){
    if(bottom<=viewTop||top>=viewBottom)return BtListButtonVisibility::Hidden;
    return top>=viewTop&&bottom<=viewBottom?BtListButtonVisibility::Full:BtListButtonVisibility::Partial;
}
inline float BtTrayHeight(float available){return (std::min)(available,540.f);}
struct BtDetailLayout {DeviceRect name,status,action,forget;};
inline float BtDetailHeight(float width){return width>=355.f?54.f:72.f;}
inline BtDetailLayout LayoutBtDetail(float w,float h,bool paired){
    const float button=(std::min)(104.f,w*.40f);
    const float end=w-(paired?49.f:10.f),start=end-button;
    const float nameW=(std::max)(0.f,start-24.f);
    if(w>=355.f){
        const float y=(h-28.f)*.5f;
        return {{12.f,5.f,nameW,20.f},{12.f,27.f,nameW,20.f},
            {start,y,button,28.f},{w-39.f,y-1.f,30.f,30.f}};
    }
    const float y=h-36.f;
    return {{12.f,6.f,w-22.f,(std::max)(0.f,y-12.f)},
        {12.f,y,nameW,28.f},{start,y,button,28.f},
        {w-39.f,y-1.f,30.f,30.f}};
}
struct BtSheetLayout { DeviceRect title,summary,devices,shared,mode,action,body; float switchX,settingsX,closeX,headerY; };
inline BtSheetLayout LayoutBtSheet(float w,float h){
    constexpr float pad=12, gap=6;
    const float right=w-pad, titleW=(std::max)(0.f,w-150.f);
    const bool wide=w>=445.f;
    const float controlsY=wide?60.f:92.f;
    const float modeW=64.f;
    const float actionW=(std::min)(150.f,right-pad-modeW-gap);
    const float bodyY=controlsY+36.f;
    return {{pad,7,titleW,25},{pad,38,w-2*pad,17},
        {pad,58,73,30},{pad+73+gap,58,110,30},
        {wide?right-actionW-gap-modeW:pad,controlsY,modeW,27},
        {right-actionW,controlsY,actionW,28},{pad,bodyY,w-2*pad,(std::max)(0.f,h-bodyY-10)},
        w-114,w-64,w-28,21};
}
// A signal fan needs physical space for readable arcs and tags. Keep the
// existing split header/footer, but allow the Wi-Fi sheet extra height on
// screens that can fit it; the other control sheets remain compact.
inline float WifiTrayHeight(float available){return (std::min)(available,540.f);}
struct WifiSheetLayout { DeviceRect title,summary,mode,scan,body,footer,label,name,details,disconnect,forget; float switchX,settingsX,closeX,headerY; bool mapRoom; };
inline WifiSheetLayout LayoutWifiSheet(float w,float h,bool joining=false){
    constexpr float pad=12.f,gap=8.f;
    const float right=w-pad,inner=w-2*pad;
    const bool headerWide=w>=500.f;
    const bool footerWide=w>=425.f&&!joining;
    const float buttons=(std::min)(112.f,(inner-gap)*.5f);
    // Restore a full-width signal field. On wide drawers the scan/view
    // controls share the title row, and connection actions sit beside (not
    // on top of) the SSID and its signal line. Narrow layouts stack only
    // the controls that must stack.
    const float bodyY=headerWide?60.f:91.f;
    const float footerH=joining?114.f:footerWide?73.f:101.f;
    const float footerY=(std::max)(bodyY,h-footerH);
    const float bodyH=(std::max)(0.f,footerY-bodyY-6.f);
    const float nameW=footerWide?inner-209.f:inner;
    const float actionY=footerY+(footerWide?22.f:61.f);
    const float actionX=footerWide?right-197.f:pad;
    return {{pad,7,(std::max)(0.f,w-(headerWide?404.f:150.f)),25},{pad,38,inner,18},
        {headerWide?w-374.f:right-2*buttons-gap,headerWide?6.f:58.f,buttons,30},
        {headerWide?w-254.f:right-buttons,headerWide?6.f:58.f,buttons,30},
        {pad,bodyY,inner,bodyH},{pad,footerY,inner,(std::max)(0.f,h-footerY-5.f)},
        {pad,footerY+1,inner,11},{pad,footerY+12,nameW,25},{pad,footerY+39,nameW,18},
        {actionX,actionY,105,30},{actionX+113.f,actionY,84,30},w-114,w-64,w-28,21,
        inner>=220.f&&bodyH>=100.f};
}
}
