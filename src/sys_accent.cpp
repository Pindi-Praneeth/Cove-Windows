#include "accent.h"

#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.UI.ViewManagement.h>

#include <atomic>

namespace sys {

namespace WUV = winrt::Windows::UI::ViewManagement;

struct WinAccent::Impl {
    WUV::UISettings ui{nullptr}; // made on first use, freed with Stop
    WUV::UISettings::ColorValuesChanged_revoker changed;
    std::shared_ptr<std::atomic<HWND>> notify = std::make_shared<std::atomic<HWND>>(nullptr); // the event fires on a pool thread
    UINT msg = 0;
    bool Make() {
        if (ui) return true;
        try {
            ui = WUV::UISettings();
        } catch (...) {
            OutputDebugStringW(L"[accent] UISettings unavailable\n");
        }
        return ui != nullptr;
    }
};

WinAccent::WinAccent() : impl(std::make_unique<Impl>()) {}

WinAccent::~WinAccent() { Stop(); }

int WinAccent::Read() {
    bool held = impl->ui != nullptr;
    if (!impl->Make()) return -1;
    int rgb = -1;
    try {
        auto c = impl->ui.GetColorValue(WUV::UIColorType::Accent);
        rgb = c.R << 16 | c.G << 8 | c.B;
    } catch (...) {
        OutputDebugStringW(L"[accent] GetColorValue failed\n");
    }
    if (!held && !impl->changed) impl->ui = nullptr; // a one-off read keeps nothing around
    return rgb;
}

int WinAccent::SystemLook() {
    // The app-mode setting is independent of the Windows shell/system mode.
    // UISettings foreground is a fallback when this per-user value is unavailable.
    DWORD light = 0, size = sizeof(light);
    if (RegGetValueW(HKEY_CURRENT_USER,L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                     L"AppsUseLightTheme",RRF_RT_REG_DWORD,nullptr,&light,&size)==ERROR_SUCCESS && light<=1)
        return light ? 1 : 0;
    if (!impl->Make()) return -1;
    try {
        auto c = impl->ui.GetColorValue(WUV::UIColorType::Foreground);
        return 5 * c.G + 2 * c.R + c.B > 8 * 128 ? 0 : 1;
    } catch (...) {
        return -1;
    }
}

void WinAccent::Watch(HWND notify, UINT msg) {
    impl->notify->store(notify);
    impl->msg = msg;
    if (impl->changed || !impl->Make()) return;
    try {
        auto target = impl->notify;
        UINT m = msg;
        impl->changed = impl->ui.ColorValuesChanged(winrt::auto_revoke, [target, m](auto&&, auto&&) {
            if (HWND h = target->load()) PostMessageW(h, m, 0, 0); // also fires for light/dark switches: the drawer just re-reads
        });
    } catch (...) {
        OutputDebugStringW(L"[accent] ColorValuesChanged unavailable\n");
    }
}

void WinAccent::Stop() {
    impl->notify->store(nullptr);
    impl->changed.revoke();
    impl->ui = nullptr;
}

}
