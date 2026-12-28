#pragma once
#include "app_icon_ids.h"

namespace app_icon {
inline constexpr int kBlack=0,kWhite=1;
inline constexpr int Choice(int stored){return stored==kWhite?kWhite:kBlack;}
inline constexpr int AppResource(int choice){return Choice(choice)==kWhite?IDI_COVE_APP_WHITE:IDI_COVE_APP_BLACK;}
inline constexpr int TrayResource(bool lightTaskbar){
    // Transparent crimson mark: brighter on dark, deeper on light.
    return lightTaskbar?IDI_COVE_TRAY_LIGHT_TASKBAR:IDI_COVE_TRAY_DARK_TASKBAR;
}
inline constexpr int ShortcutIndex(int choice){return -AppResource(choice);} // negative selects the resource ID, not its order
}
