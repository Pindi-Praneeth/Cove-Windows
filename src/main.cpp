#include "verification.h"
#include "feeds.h"
#include <windows.h>
#include <objbase.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <shobjidl.h>
#include <propkey.h>
#include <propvarutil.h>
#include <wrl/client.h>

#include <algorithm>
#include <memory>
#include <string>

#include "backup.h"
#include "app_icons.h"
#include "config.h"
#include "cove.h"
#include "drawer.h"
#include "find_shortcut.h"
#include "faces_state.h"
#include "gfx.h"
#include "model.h"
#include "glyphs.h"
#include "sys_clips.h"
#include "sys_sound.h"
#include "sys_toast.h"
#include "tray.h"
#include "version.h"

#pragma comment(lib, "propsys.lib")

namespace {

constexpr UINT kTrayId = 1;
constexpr int kAlarmRingTicks = 120, kAlarmBellEvery = 3; // a ringing alarm's bell: every 3 s for two minutes, then it waits quietly
constexpr int kDrinkRetrySec = 60; // a water reminder with nowhere to show: tried again this much later
constexpr int kHotId = 1; // the open-the-panel shortcut
constexpr int kFindHotId = 3;
constexpr int kQuickShelfHotId = 2; // opt-in; distinct from mixer/rail keys
constexpr UINT_PTR kSecTimer = 1;
constexpr const wchar_t* kRunKey = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run"; // per-user autostart
constexpr const wchar_t* kBootArg = L"--boot"; // on the startup entry: a launch at sign-in, which greets with the home page
constexpr const wchar_t* kLogonArg = L"--logon"; // on the logon task too: it obeys the startup entry's switch
constexpr const wchar_t* kApprovedKey = L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\StartupApproved\\Run";
constexpr int kBootTries = 20; // at sign-in the gpu, the shell and the screens can lag behind us: ~a minute of tries before giving up
constexpr DWORD kBootWaitMs = 3000;
constexpr DWORD kTaskGoneMs = 2000; // long enough for the scheduler to take the task away before this short-lived launch ends
constexpr unsigned kShellFastTicks = 120; // tray icon and fullscreen notices: retried every second for two minutes, then every half minute
constexpr unsigned kShellSlowTicks = 30;
constexpr LONGLONG kLogMax = 256 << 10; // cove.log starts over past this
constexpr DWORD kSavesWaitMs = 5000; // clips still being written as we go: waited for this long at most
constexpr UINT_PTR kMixTimer = 3; // the mixer's meters and ducking, only while they need it
constexpr UINT kMixMs = 100;
constexpr int kMixIcon = 0xE429; // the banner's mark: tune
constexpr int kMixKeyId = 0x4D00; // the mixer's shortcuts, Model::kMixKeys ids from here
constexpr UINT_PTR kIniTimer = 2; // cove.ini changed: read it once the editor is done writing
constexpr UINT kIniSettleMs = 300;
constexpr int kIniTries = 20; // ~6 s of a file that can't be opened, then it waits for the next change
using namespace tray; // menu command ids
}
namespace sys {
void LogonTask(const std::wstring& name, const std::wstring& exe, const std::wstring& args, bool on); // sys_logon.cpp
}
namespace {

struct App {
    bool verifying = false;
    std::wstring dir, cfgPath, exePath;
    Config cfg;
    std::unique_ptr<Model> model;
    std::unique_ptr<Drawer> drawer;
    HWND host = nullptr; // hidden window owning tray + timer
    UINT tbMsg = 0; // TaskbarCreated, explorer restarted
    HICON trayIcon = nullptr; // ours to free when the taskbar's theme swaps it
    int trayResource=0;
    UINT trayDpi=0;
    bool trayOn = false; // the shell took the icon; early at sign-in it may not be there yet
    bool appbar = false; // registered for fullscreen notices
    cove::FindShortcut findKey;
    int quickShelfBound = -1; // no repeated registrations when another app holds a shortcut
    HANDLE mutex = nullptr; // single instance guard
    sys::Updater updater;
    unsigned ticks = 0; // seconds since launch, schedules update checks
    bool restartPending = false; // new exe swapped in, restart once idle
    HANDLE iniWatch = INVALID_HANDLE_VALUE; // the exe's folder, told when a file in it is written
    FILETIME iniTime{}; // cove.ini as last read
    int iniTries = 0; // reads put off because the file couldn't be opened
};

App* app = nullptr; // global so window procs can reach it

void Log(const std::wstring& s) {
    std::wstring line = s + L"\r\n", path = app->dir + L"\\cove.log";
    WIN32_FILE_ATTRIBUTE_DATA fa;
    if (GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &fa) && (((LONGLONG)fa.nFileSizeHigh << 32) | fa.nFileSizeLow) > kLogMax)
        MoveFileExW(path.c_str(), (path + L".old").c_str(), MOVEFILE_REPLACE_EXISTING); // one generation kept, never grows without end
    HANDLE f = CreateFileW(path.c_str(), FILE_APPEND_DATA, FILE_SHARE_READ, nullptr, OPEN_ALWAYS, 0, nullptr); // append, create if missing
    if (f == INVALID_HANDLE_VALUE) return;
    int n = WideCharToMultiByte(CP_UTF8, 0, line.c_str(), (int)line.size(), nullptr, 0, nullptr, nullptr); // size pass, then convert
    std::string utf8(n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, line.c_str(), (int)line.size(), utf8.data(), n, nullptr, nullptr);
    DWORD written;
    WriteFile(f, utf8.data(), (DWORD)utf8.size(), &written, nullptr);
    CloseHandle(f);
}

std::wstring InstallDir() { // %LOCALAPPDATA%\Programs\Cove, per-user, no admin needed
    wchar_t* base = nullptr;
    std::wstring dir;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_UserProgramFiles, 0, nullptr, &base))) dir = std::wstring(base) + L"\\CovePreview";
    CoTaskMemFree(base);
    return dir;
}

bool CopyIfChanged(const std::wstring& from, const std::wstring& to) {
    WIN32_FILE_ATTRIBUTE_DATA a, b;
    if (!GetFileAttributesExW(from.c_str(), GetFileExInfoStandard, &a)) return false;
    if (GetFileAttributesExW(to.c_str(), GetFileExInfoStandard, &b) && CompareFileTime(&a.ftLastWriteTime, &b.ftLastWriteTime) <= 0)
        return true; // target same or newer (e.g. auto-updated), keep it
    return CopyFileW(from.c_str(), to.c_str(), FALSE) != FALSE;
}

bool Install(const std::wstring& dst) { // copy the exe (fonts are inside it) so boot never depends on the build folder
    if (dst.empty()) return false;
    int r = SHCreateDirectoryExW(nullptr, dst.c_str(), nullptr); // creates parents too
    if (r != ERROR_SUCCESS && r != ERROR_ALREADY_EXISTS && r != ERROR_FILE_EXISTS) return false;
    if (!CopyIfChanged(app->exePath, dst + L"\\Cove.exe")) return false;

    std::wstring ini = dst + L"\\cove.ini";
    if (GetFileAttributesW(ini.c_str()) == INVALID_FILE_ATTRIBUTES) CopyFileW(app->cfgPath.c_str(), ini.c_str(), TRUE); // carry settings over once, never clobber
    return true;
}

std::wstring BootExe() { // exe the run key launches at sign-in, unquoted, empty if none
    wchar_t value[MAX_PATH * 2];
    DWORD size = sizeof(value);
    if (RegGetValueW(HKEY_CURRENT_USER, kRunKey, L"Cove Preview", RRF_RT_REG_SZ, nullptr, value, &size) != ERROR_SUCCESS) return L"";
    std::wstring v = value;
    if (v.size() >= 2 && v.front() == L'"') v = v.substr(1, v.find(L'"', 1) - 1); // strip quotes
    return v;
}

bool StartupOn() { // any existing copy counts, wherever it lives
    std::wstring exe = BootExe();
    if (exe.empty() || GetFileAttributesW(exe.c_str()) == INVALID_FILE_ATTRIBUTES) return false; // no entry, or exe deleted
    BYTE flags[12] = {};
    DWORD size = sizeof(flags);
    if (RegGetValueW(HKEY_CURRENT_USER, kApprovedKey, L"Cove Preview", RRF_RT_REG_BINARY, nullptr, flags, &size) == ERROR_SUCCESS)
        return (flags[0] & 1) == 0; // settings > startup toggle: odd first byte = disabled
    return true;
}

void SetBoot(const std::wstring& exe) { // point the run key at exe and clear any settings disable
    std::wstring cmd = L"\"" + exe + L"\" " + kBootArg; // quoted for paths with spaces
    RegSetKeyValueW(HKEY_CURRENT_USER, kRunKey, L"Cove Preview", REG_SZ, cmd.c_str(), (DWORD)((cmd.size() + 1) * sizeof(wchar_t)));
    BYTE flags[12] = {2}; // 2 = enabled
    RegSetKeyValueW(HKEY_CURRENT_USER, kApprovedKey, L"Cove Preview", REG_BINARY, flags, sizeof(flags));
}

void SyncLogon() { sys::LogonTask(L"Cove Preview", BootExe(), std::wstring(kBootArg) + L" " + kLogonArg, StartupOn()); } // follows the startup entry, task manager's switch included

void Restart(const std::wstring& exe);
void SetStartup(bool on) {
    std::wstring dst = InstallDir();
    if (!on) {
        RegDeleteKeyValueW(HKEY_CURRENT_USER, kRunKey, L"Cove Preview");
        SyncLogon();
        return;
    }
    if (!Install(dst)) { // nothing safe to point at
        Log(L"Could not copy Cove to " + dst);
        return;
    }
    SetBoot(dst + L"\\Cove.exe");
    SyncLogon();
    if (_wcsicmp(app->dir.c_str(), dst.c_str()) != 0) Restart(dst + L"\\Cove.exe"); // switch over to the installed copy
}

void StartShortcut() { // a shortcut in the start menu, so cove can be found again after it's closed; rewritten only when it points somewhere else
    PWSTR programs = nullptr;
    if (FAILED(SHGetKnownFolderPath(FOLDERID_Programs, 0, nullptr, &programs))) return;
    std::wstring lnk = std::wstring(programs) + L"\\Cove Preview.lnk";
    CoTaskMemFree(programs);
    std::wstring target = app->exePath, inst = InstallDir() + L"\\Cove.exe";
    if (_wcsicmp(BootExe().c_str(), inst.c_str()) == 0 && GetFileAttributesW(inst.c_str()) != INVALID_FILE_ATTRIBUTES) target = inst; // the copy that starts with windows and gets updated
    toast::Register(target); // a notification's buttons open this same copy
    Microsoft::WRL::ComPtr<IShellLinkW> link;
    Microsoft::WRL::ComPtr<IPersistFile> file;
    Microsoft::WRL::ComPtr<IPropertyStore> props;
    if (FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&link))) || FAILED(link.As(&file))) return;
    wchar_t now[MAX_PATH] = {};
    bool same = SUCCEEDED(file->Load(lnk.c_str(), STGM_READWRITE)) && SUCCEEDED(link->GetPath(now, MAX_PATH, nullptr, SLGP_RAWPATH)) && _wcsicmp(now, target.c_str()) == 0; // read and write: loaded read only, its properties can't be set
    if (FAILED(link.As(&props))) return; // only after the load: the store is the loaded shortcut's own
    PROPVARIANT had;
    PropVariantInit(&had);
    bool tagged = same && SUCCEEDED(props->GetValue(PKEY_AppUserModel_ID, &had)) && had.vt == VT_LPWSTR && had.pwszVal && !wcscmp(had.pwszVal, toast::kAppId); // windows finds our notifications' name and icon through this
    PropVariantClear(&had);
    // Only this app-owned Start menu shortcut is updated. Existing Explorer
    // pins and external shortcuts may retain their own icons until refreshed.
    const int iconIndex=app_icon::ShortcutIndex(app->model->appIcon);
    wchar_t currentIcon[MAX_PATH]{};
    int currentIndex=0;
    const bool sameIcon=same&&SUCCEEDED(link->GetIconLocation(currentIcon,MAX_PATH,&currentIndex))&&
        !_wcsicmp(currentIcon,target.c_str())&&currentIndex==iconIndex;
    if (same && tagged && sameIcon) return; // already right: nothing written
    std::wstring dir = target.substr(0, target.find_last_of(L'\\'));
    link->SetPath(target.c_str());
    link->SetWorkingDirectory(dir.c_str());
    link->SetDescription(L"Cove Preview");
    link->SetIconLocation(target.c_str(), iconIndex);
    PROPVARIANT id;
    if (SUCCEEDED(InitPropVariantFromString(toast::kAppId, &id))) {
        props->SetValue(PKEY_AppUserModel_ID, id);
        props->Commit();
        PropVariantClear(&id);
    }
    file->Save(lnk.c_str(), TRUE);
}

void MarkBoot() { // entries written before the greeting existed get the flag once
    wchar_t value[MAX_PATH * 2];
    DWORD size = sizeof(value);
    if (RegGetValueW(HKEY_CURRENT_USER, kRunKey, L"Cove Preview", RRF_RT_REG_SZ, nullptr, value, &size) != ERROR_SUCCESS) return;
    std::wstring v = value;
    if (v.empty() || v.front() != L'"' || v.find(kBootArg) != std::wstring::npos) return; // unquoted: a path with words after it wouldn't parse
    v = v + L" " + kBootArg;
    RegSetKeyValueW(HKEY_CURRENT_USER, kRunKey, L"Cove Preview", REG_SZ, v.c_str(), (DWORD)((v.size() + 1) * sizeof(wchar_t))); // startup approval untouched: on or off as the user left it
}

void SyncBoot() { // launch-time housekeeping once startup is known to be on
    std::wstring dst = InstallDir(), inst = dst + L"\\Cove.exe", boot = BootExe();
    if (_wcsicmp(app->dir.c_str(), dst.c_str()) == 0) { // we are the installed copy
        return;
    }
    if (_wcsicmp(boot.c_str(), app->exePath.c_str()) == 0) { // entry points at this build folder: move it somewhere safe
        if (Install(dst)) SetBoot(inst);
    } else if (_wcsicmp(boot.c_str(), inst.c_str()) == 0) {
        Install(dst); // newer build run: refresh the boot copy
    } // else a copy the user placed elsewhere, leave it alone
}

UINT TrayDpi(){
    // Notifications live on Explorer's taskbar, not on the invisible host's
    // monitor. Ask only on startup/relevant display or theme notifications.
    const HWND taskbar=FindWindowW(L"Shell_TrayWnd",nullptr);
    UINT dpi=taskbar?GetDpiForWindow(taskbar):0;
    if(!dpi)dpi=GetDpiForWindow(app->host);
    return dpi?dpi:96;
}

void UpdateTray(bool add){
    if(verification::Active()||!app->host||(!add&&!app->trayOn))return;
    const UINT dpi=TrayDpi();
    const int resource=app_icon::TrayResource(app_icon::TaskbarLight());
    const bool same=app->trayIcon&&resource==app->trayResource&&dpi==app->trayDpi;
    if(same&&!add)return;
    HICON icon=same?app->trayIcon:static_cast<HICON>(LoadImageW(GetModuleHandleW(nullptr),
        MAKEINTRESOURCEW(resource),IMAGE_ICON,GetSystemMetricsForDpi(SM_CXSMICON,dpi),
        GetSystemMetricsForDpi(SM_CYSMICON,dpi),LR_DEFAULTCOLOR));
    if(!icon)return; // a failed load must not erase the old valid mark
    NOTIFYICONDATAW nid={sizeof(nid)};
    nid.hWnd=app->host;nid.uID=kTrayId;nid.uFlags=NIF_ICON;nid.hIcon=icon;
    if(add){
        nid.uFlags|=NIF_MESSAGE|NIF_TIP;
        nid.uCallbackMessage=WM_APP_TRAY;
        wcscpy_s(nid.szTip,L"Cove");
    }
    const bool accepted=(add&&Shell_NotifyIconW(NIM_ADD,&nid))||Shell_NotifyIconW(NIM_MODIFY,&nid);
    app->trayOn=accepted;
    if(accepted&&!same){
        if(app->trayIcon)DestroyIcon(app->trayIcon);
        app->trayIcon=icon;app->trayResource=resource;app->trayDpi=dpi;
    }else if(!accepted&&!same)DestroyIcon(icon); // shell didn't take the new mark; normal shell retry handles this
}
void AddTray(){UpdateTray(true);}

void AddAppbar() { // only for the shell's fullscreen notices; a restarted explorer forgets it, so it's made again
    APPBARDATA abd = {sizeof(abd)};
    abd.hWnd = app->host;
    abd.uCallbackMessage = WM_APP_APPBAR;
    if (app->appbar) SHAppBarMessage(ABM_REMOVE, &abd); // the old registration, if the shell still has it
    app->appbar = SHAppBarMessage(ABM_NEW, &abd) != FALSE;
}

void SyncMix() { // the mixer's fast timer and shortcuts, only while something needs them
    static bool fast = false, keys = false;
    Model& m = *app->model;
    if (m.DeskFast() != fast) {
        fast = !fast;
        if (fast) SetTimer(app->host, kMixTimer, kMixMs, nullptr);
        else KillTimer(app->host, kMixTimer);
    }
    bool want = m.desk.keys && m.deskEngine.Owner(); // one app takes the keys: the one applying the mix
    if (want == keys) return;
    keys = want;
    static constexpr UINT kVk[Model::kMixKeys] = {'M', 'P', VK_OEM_4, VK_OEM_6, '1', '2', '3', '4', '5', '6', '7', '8'}; // ctrl+alt+: mic, profile, [ chat, ] game, groups
    for (int k = 0; k < Model::kMixKeys; ++k)
        if (want) RegisterHotKey(app->host, kMixKeyId + k, MOD_CONTROL | MOD_ALT | MOD_NOREPEAT, kVk[k]); // a key another app holds is skipped
        else UnregisterHotKey(app->host, kMixKeyId + k);
}

void RetryShell() { // early at sign-in explorer may not take the icon or the appbar yet: asked again until it does
    if (app->trayOn && app->appbar) return;
    if (app->ticks > kShellFastTicks && app->ticks % kShellSlowTicks) return; // a shell that never comes: a calm retry
    if (!app->trayOn) AddTray();
    if (!app->appbar) AddAppbar();
    if (app->trayOn && app->appbar) Log(L"Shell ready after " + std::to_wstring(app->ticks) + L" s");
}

void RemoveTray() {
    NOTIFYICONDATAW nid = {sizeof(nid)};
    nid.hWnd = app->host;
    nid.uID = kTrayId;
    Shell_NotifyIconW(NIM_DELETE, &nid);
}

void Notify(const wchar_t* title, const wchar_t* text, const std::vector<toast::Button>& buttons = {}, bool stay = false) {
    if (toast::Show(title, text, buttons, stay)) return; // windows' own notification: our name and icon, and buttons that act
    NOTIFYICONDATAW nid = {sizeof(nid)}; // notifications off for us, or no shortcut yet: the tray's notice still says it
    nid.hWnd = app->host;
    nid.uID = kTrayId;
    nid.uFlags = NIF_INFO;
    nid.dwInfoFlags = NIIF_INFO | NIIF_NOSOUND; // silent, our own sound plays
    wcscpy_s(nid.szInfoTitle, title);
    wcscpy_s(nid.szInfo, text);
    Shell_NotifyIconW(NIM_MODIFY, &nid);
}

void SyncTrayAccess() {
    constexpr float kMenuMax = 1.5f; // a menu has a screen edge to stay inside
    tray::SetAccess((std::min)(app->model->TextPct() / 100.0f, kMenuMax), app->model->a11yReader != 0);
}

void ShowMenu() {
    SyncTrayAccess();
    tray::Show(app->host, app->drawer->Shell(), StartupOn()); // themed popup, picks arrive as WM_COMMAND
}

FILETIME IniTime() {
    WIN32_FILE_ATTRIBUTE_DATA fa{};
    GetFileAttributesExW(app->cfgPath.c_str(), GetFileExInfoStandard, &fa);
    return fa.ftLastWriteTime;
}

void SyncQuickShelfKey() {
    if (!app->model || !app->host) return;
    const int find=app->verifying?0:app->model->findShortcut;
    if(app->findKey.Sync(find,
        [](UINT mods,UINT key){return RegisterHotKey(app->host,kFindHotId,mods,key)!=FALSE;},
        []{UnregisterHotKey(app->host,kFindHotId);})){
        app->model->findRegistered=app->findKey.registered;
        if(find&&!app->findKey.registered)Log(L"Find shortcut unavailable. Choose another in Shortcuts.");
        if(app->drawer)app->drawer->Repaint();
    }
    const int choice=app->verifying?0:std::clamp(app->model->quickShelfKey,0,3);
    if (app->quickShelfBound==choice) return;
    UnregisterHotKey(app->host,kQuickShelfHotId);
    app->quickShelfBound=choice;
    app->model->quickShelfRegistered=false;
    if (choice) {
        const UINT mods=choice==2?(MOD_CONTROL|MOD_ALT|MOD_SHIFT):(MOD_WIN|MOD_ALT);
        const UINT key=choice==3?'S':'V';
        app->model->quickShelfRegistered=RegisterHotKey(app->host,kQuickShelfHotId,mods|MOD_NOREPEAT,key)!=FALSE;
        if (!app->model->quickShelfRegistered) Log(L"Quick Shelf shortcut is taken; choose another shortcut");
    }
    if (app->drawer) app->drawer->Repaint();
}

void ReloadIni() { // cove.ini was saved: read it again, no restart needed
    FILETIME now = IniTime();
    if (CompareFileTime(&now, &app->iniTime) == 0) return; // the log or another file in the folder, not the config
    HANDLE probe = CreateFileW(app->cfgPath.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (probe == INVALID_HANDLE_VALUE) { // mid-save (renamed away) or held by the editor: looked at again shortly, never read as missing and reset to defaults
        if (++app->iniTries < kIniTries) SetTimer(app->host, kIniTimer, kIniSettleMs, nullptr);
        return;
    }
    CloseHandle(probe);
    app->iniTries = 0;
    app->iniTime = now;
    UINT mods = app->cfg.hotMods, key = app->cfg.hotKey;
    app->cfg = Config::Load(app->cfgPath); // the drawer and model hold a reference to this same object
    if (app->model) {
        app->model->Prefetch(); // sync weather permission even when turning it off
        app->model->OnWx();
    }
    for (const auto& w : app->cfg.warns) Log(w);
    if (mods != app->cfg.hotMods || key != app->cfg.hotKey) { // a new shortcut
        UnregisterHotKey(app->host, kHotId);
        if (app->cfg.hotKey && !RegisterHotKey(app->host, kHotId, app->cfg.hotMods | MOD_NOREPEAT, app->cfg.hotKey)) Log(L"The shortcut is taken by another app");
    }
    app->findKey.bound=-1;
    app->quickShelfBound=-1; SyncQuickShelfKey(); // a config shortcut may have released a collision
    if (app->drawer) app->drawer->Reconfig();
    Log(L"Reloaded cove.ini");
}

void Restart(const std::wstring& exe) {
    if (app->mutex) {
        ReleaseMutex(app->mutex); // free guard so new instance can start
        CloseHandle(app->mutex);
        app->mutex = nullptr;
    }
    ShellExecuteW(nullptr, L"open", exe.c_str(), nullptr, nullptr, SW_SHOWNORMAL); // relaunch self, then quit
    PostQuitMessage(0);
}

void Relaunch() { // an update staged: the new copy starts, waits for us to go, then takes our place
    if (app->restartPending && sys::StartUpdate()) {
        if (app->mutex) ReleaseMutex(app->mutex), CloseHandle(app->mutex), app->mutex = nullptr;
        PostQuitMessage(0);
        return;
    }
    Restart(app->exePath);
}

LRESULT CALLBACK HostProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    const bool taskbarColor=msg==WM_SETTINGCHANGE&&wp==0&&lp&&
        !wcsncmp(reinterpret_cast<const wchar_t*>(lp),L"ImmersiveColorSet",18);
    if(app&&app->host==hwnd&&(taskbarColor||msg==WM_THEMECHANGED||msg==WM_DISPLAYCHANGE||
        msg==WM_DPICHANGED||(msg==WM_SETTINGCHANGE&&wp==SPI_SETHIGHCONTRAST))){
        UpdateTray(false);
        if(taskbarColor)return 0; // preserve existing theme broadcast behavior
    }
    if (app && app->tbMsg != 0 && msg == app->tbMsg) { // explorer restarted, icon and appbar lost
        AddTray();
        AddAppbar();
        if (app->drawer) app->drawer->SetFull(false); // its "fullscreen is over" died with it
        return 0;
    }
    switch (msg) {
    case WM_APP_APPICON:
        if(app&&app->model&&!app->verifying)StartShortcut();
        return 0;
    case WM_TIMER:
        if (wp == kIniTimer) {
            KillTimer(hwnd, kIniTimer);
            ReloadIni();
            return 0;
        }
        if (wp == kMixTimer && app->model) {
            app->model->DeskTick(kMixMs / 1000.0f, true);
            if (app->model->mixerOpen) app->drawer->Repaint(); // the meters move
            return 0;
        }
        if (wp == kSecTimer && app->model) {
            app->model->Tick();
            cove::Tick(*app->model);
            cove::UpdatePins(false); // refresh stats, clock, timer
            ++app->ticks;
            if(verification::perf)++verification::secondTicks;
            if (!app->verifying) RetryShell();
            if (app->ticks == 3) app->model->Prefetch(); // weather is ready before the panel first opens

            if (app->restartPending && !app->drawer->Busy() && !app->drawer->UnderFullscreen()) Relaunch(); // never yank the panel away mid-use, nor a game or a video out of fullscreen: a starting copy can take the focus
            app->drawer->OnSecond();
            SyncQuickShelfKey();
            if (faces::state::WaterDue() && !app->drawer->AskDrink()) faces::state::WaterLater(kDrinkRetrySec); // the panel's open or a game has the screen: soon, not a whole wait later
            SyncMix();
            if (int ev = app->model->focusEvent) { // a focus block or a break just ended
                app->model->focusEvent = 0;
                const wchar_t* title = ev == 1 ? L"Focus done" : L"Break's over";
                std::wstring detail = ev == 1 ? std::to_wstring(app->model->breakMin) + L" min break, then round " + std::to_wstring(app->model->focusRound + 1)
                                              : L"Round " + std::to_wstring(app->model->focusRound) + L", " + std::to_wstring(app->model->focusMin) + L" min";
                sound::Play(ev == 1 ? sound::Cue::FocusDone : sound::Cue::BreakDone); // falling to ease off, rising to begin again
                // One completion notice: Windows is a fallback if Cove cannot peek.
                if(app->drawer->PeekCompletion(title, detail, ev==1?glyph::Eco:glyph::Coffee)){
                    if(ev==1)app->drawer->Celebrate(finish::Kind::Focus,app->model->focusCompletedAt);
                }else Notify(title, detail.c_str());
            }
            if (app->model->TimerDone()) { // countdown just hit zero
                std::wstring detail = app->model->TimerName() + L" timer is up";
                sound::Play(sound::Cue::Timer);
                if(app->drawer->PeekCompletion(L"Timer finished", detail,glyph::Timer))
                    app->drawer->Celebrate(finish::Kind::Timer,app->model->timerCompletedAt);
                else Notify(L"Timer finished", detail.c_str(), {{L"Start again", L"again"}}); // fallback only; keep alarm notices actionable
            }
            if (app->model->TickAlarms()) {
                app->model->alarmBellTick = 0;
                sound::Play(sound::Cue::Alarm);
                if (const Alarm* a = app->model->alarms.Ringing()) {
                    std::wstring alarmText = AlarmStore::FormatTime(a->hour, a->minute);
                    if (!a->label.empty()) alarmText += L" - " + a->label;
                    Notify(L"Alarm", alarmText.c_str(), {{L"Snooze 5 min", L"snooze"}, {L"Dismiss", L"dismiss"}}, true); // stays until it's answered, as an alarm should
                }
                app->drawer->RingAlarm();
            } else if (app->model->alarms.Ringing()) {
                ++app->model->alarmBellTick;
                if (app->model->alarmBellTick < kAlarmRingTicks && app->model->alarmBellTick % kAlarmBellEvery == 0) sound::Play(sound::Cue::Alarm);
            }
        }
        return 0;
    case WM_APP_UPDATE:
        switch (wp) {
        case sys::Updater::kInstalled:
            tray::SetUpdate(tray::Upd::Installed, app->updater.Applied());
            app->restartPending = true;
            break;
        case sys::Updater::kDownloading: tray::SetUpdate(tray::Upd::Downloading, app->updater.Applied()); break;
        case sys::Updater::kCurrent: tray::SetUpdate(tray::Upd::Current); break;
        case sys::Updater::kOffline: tray::SetUpdate(tray::Upd::Offline); break;
        case sys::Updater::kUnverified: tray::SetUpdate(tray::Upd::Unverified); break;
        default: tray::SetUpdate(tray::Upd::Failed); break;
        }
        return 0;
    case WM_HOTKEY:
        if(wp==kFindHotId&&app->drawer&&app->model&&app->findKey.Accept(app->model->findShortcut,lp))
            app->drawer->KeyFind();
        if (wp == kHotId && app->drawer) app->drawer->KeyOpen(); // the shortcut
        if (wp == kQuickShelfHotId && app->drawer && app->model && app->model->quickShelfKey && app->model->quickShelfRegistered) app->drawer->KeyQuickShelf();
        if (wp >= kMixKeyId && wp < kMixKeyId + Model::kMixKeys && app->model) { // a mixer shortcut
            app->model->DeskKey((int)wp - kMixKeyId);
            if (!app->model->deskSay.empty()) app->drawer->Peek(L"Mixer", app->model->deskSay, kMixIcon), app->model->deskSay.clear();
        }
        return 0;
    case WM_APP_TRAY:
        if (LOWORD(lp) == WM_LBUTTONUP) app->drawer->Toggle(); // left click opens/closes
        else if (LOWORD(lp) == WM_RBUTTONUP || LOWORD(lp) == WM_CONTEXTMENU) ShowMenu(); // right click or keyboard menu
        return 0;
    case WM_APP_APPBAR:
        if (wp == ABN_FULLSCREENAPP && app->cfg.hideFull) app->drawer->SetFull(lp != 0); // hide while game/video fullscreen
        return 0;
    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case kOpen: app->drawer->Toggle(); break;
        case kSettings: app->drawer->ShowSettings(); break;
        case kConfig: ShellExecuteW(nullptr, L"open", L"notepad.exe", (L"\"" + app->cfgPath + L"\"").c_str(), nullptr, SW_SHOWNORMAL); break; // edit ini in notepad
        case kStartup: SetStartup(!StartupOn()); break;
        case kRestart: Relaunch(); break;
        case kUpdate: break;
        case kExit: PostQuitMessage(0); break;
        case kWake: // started again by hand: show up, whatever sign-in left behind
            app->drawer->Wake();
            if (!app->trayOn) AddTray();
            break;
        case kPlayFull: app->drawer->PlayFull(); break; // halobar's album cover
        case kSnooze: app->model->SnoozeAlarm(); break; // a notification's buttons, through an cove: link; the banner follows on the next second
        case kDismiss: app->model->DismissAlarm(); break;
        case kAgain:
            if (int s = app->model->TimerSeconds(); s > 0) app->model->StartTimer(s);
            break;
        case kOpenPanel: app->drawer->KeyOpen(); break;
        case kExport: // from settings: windows' own dialogs, owned by the host so the panel can go
            SetForegroundWindow(hwnd); // we were just clicked: the dialog may come to the front
            if (backup::Export(hwnd, app->cfgPath)) Notify(L"Settings exported", L"Accounts are left out: connect them again after an import");
            break;
        case kImport:
            SetForegroundWindow(hwnd);
            if (backup::Import(hwnd, app->cfgPath)) Restart(app->exePath); // a clean start on the imported settings
            break;
        case kReset:
            SetForegroundWindow(hwnd); // it asks first: the question may come to the front
            if (backup::Reset(hwnd)) Restart(app->exePath);
            break;
        }
        return 0;
    case WM_ENDSESSION:
        if (wp) {
            feeds::ScreenCommand(feeds::ScreenAction::Shutdown);
            if (app && app->model) app->model->clip.Off(); // a clip still waiting for its last seconds takes what there is
            sys::clip::WaitUnderway(kSavesWaitMs); // here: windows may end us as soon as this returns
            PostQuitMessage(0); // logoff/shutdown, exit cleanly
        }
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

bool CreateHost(HINSTANCE instance) {
    WNDCLASSEXW wc = {sizeof(wc)};
    wc.lpfnWndProc = HostProc;
    wc.hInstance = instance;
    wc.lpszClassName = app->verifying ? L"CovePreviewCheckHost" : L"CoveHost";
    RegisterClassExW(&wc);
    app->host = CreateWindowExW(WS_EX_TOOLWINDOW, wc.lpszClassName, L"Cove Preview", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, instance, nullptr); // invisible, no taskbar button
    if (!app->host) return false;
    app_icon::ApplyWindow(app->host);
    app->tbMsg = RegisterWindowMessageW(L"TaskbarCreated"); // broadcast when explorer restarts
    // Keep tray commands at the host integrity level. Only the taskbar restart broadcast needs an exception.
    ChangeWindowMessageFilterEx(app->host, app->tbMsg, MSGFLT_ALLOW, nullptr);
    AddTray();
    AddAppbar();
    if (!app->verifying && (!app->trayOn || !app->appbar)) Log(L"Shell not ready at start, retrying");
    SetCoalescableTimer(app->host, kSecTimer, 1000, nullptr, 250); // 1s tick drives model
    PostMessageW(app->host, WM_TIMER, kSecTimer, 0); // the first tick now, not a second from now: the pill shows the moment the loop runs
    if (app->cfg.hotKey && !RegisterHotKey(app->host, kHotId, app->cfg.hotMods | MOD_NOREPEAT, app->cfg.hotKey)) // windows tells us when it's pressed, nothing polls
        Log(L"The shortcut is taken by another app");
    SyncQuickShelfKey();
    return true;
}

void DestroyHost() {
    if (!app->host) return;
    if (app->appbar) {
        APPBARDATA abd = {sizeof(abd)};
        abd.hWnd = app->host;
        SHAppBarMessage(ABM_REMOVE, &abd); // unregister or shell keeps stale entry
    }
    RemoveTray();
    if(app->trayIcon)DestroyIcon(app->trayIcon);
    app->trayIcon=nullptr;app->trayResource=0;app->trayDpi=0;app->trayOn=false;
    if(app->findKey.registered)UnregisterHotKey(app->host,kFindHotId);
    app->findKey={};
    UnregisterHotKey(app->host,kQuickShelfHotId); app->quickShelfBound=-1;
    DestroyWindow(app->host);
}

wchar_t crashLog[MAX_PATH] = {}; // filled at start: the crash handler mustn't build strings

LONG WINAPI Crashed(EXCEPTION_POINTERS* ep) { // the reason goes to cove.log, so a start that died at sign-in can be told apart from one that never ran
    HANDLE f = crashLog[0] ? CreateFileW(crashLog, FILE_APPEND_DATA, FILE_SHARE_READ, nullptr, OPEN_ALWAYS, 0, nullptr) : INVALID_HANDLE_VALUE;
    if (f == INVALID_HANDLE_VALUE) return EXCEPTION_CONTINUE_SEARCH;
    HMODULE mod = nullptr;
    void* at = ep && ep->ExceptionRecord ? ep->ExceptionRecord->ExceptionAddress : nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCWSTR)at, &mod);
    wchar_t name[MAX_PATH] = L"?";
    if (mod) GetModuleFileNameW(mod, name, MAX_PATH);
    char line[MAX_PATH * 3 + 96];
    int n = _snprintf_s(line, _TRUNCATE, "Crashed: code %08lX at %ls+0x%llX\r\n", ep && ep->ExceptionRecord ? ep->ExceptionRecord->ExceptionCode : 0, name,
                        (unsigned long long)((const char*)at - (const char*)mod));
    DWORD written;
    if (n > 0) WriteFile(f, line, (DWORD)n, &written, nullptr);
    CloseHandle(f);
    return EXCEPTION_CONTINUE_SEARCH; // windows' own error reporting still runs
}

template <class F> bool Boot(const wchar_t* what, F&& step) { // a start step retried with a pause instead of quitting: at sign-in it can fail only because it's early
    for (int i = 1; i <= kBootTries; ++i) {
        if (step()) {
            if (i > 1) Log(std::wstring(what) + L" worked on try " + std::to_wstring(i));
            return true;
        }
        if (i == 1) Log(std::wstring(what) + L" failed, retrying");
        Sleep(kBootWaitMs);
    }
    Log(std::wstring(what) + L" failed, giving up");
    return false;
}

void Run() {
    MSG msg;
    for (;;) {
        Drawer& d = *app->drawer;
        if (d.NeedsFrame() && !d.FrameWait()) d.Frame(); // no waitable yet, draw once to create it
        HANDLE waits[6];
        if (d.StudioNeeds() && !d.StudioWait()) d.StudioFrame();
        if (d.CapNeeds() && !d.CapWait()) d.CapFrame();
        if (d.DeskNeeds() && !d.DeskWait()) d.DeskFrame(); // no waitable yet, draw once to create it
        DWORD n = 0;
        HANDLE frame = d.NeedsFrame() ? d.FrameWait() : nullptr; // only wait on vsync while animating
        if (frame) waits[n++] = frame;
        HANDLE dash = d.BoardNeeds() ? d.BoardWait() : nullptr; // the dashboard paces itself on its own screen
        if (dash) waits[n++] = dash;
        HANDLE pill = d.DeskNeeds() ? d.DeskWait() : nullptr; // the desktop pill, only while it has something to draw
        if (pill) waits[n++] = pill;
        HANDLE studio = d.StudioNeeds() ? d.StudioWait() : nullptr; // the clip studio, only while it has something to draw
        if (studio) waits[n++] = studio;
        HANDLE cap = d.CapNeeds() ? d.CapWait() : nullptr; // the capture overlay or the screenshot editor, while something moves
        if (cap) waits[n++] = cap;
        if (app->iniWatch != INVALID_HANDLE_VALUE) waits[n++] = app->iniWatch; // a write to cove.ini wakes us, nothing polls it
        constexpr DWORD kPillPatienceMs = 250; // the pill's editor covers the screen: a signal that never comes must not leave it frozen there
        DWORD r = MsgWaitForMultipleObjectsEx(n, n ? waits : nullptr, pill ? kPillPatienceMs : INFINITE, QS_ALLINPUT, MWMO_INPUTAVAILABLE); // sleep until vsync or input, 0 cpu idle
        if (r < WAIT_OBJECT_0 + n && waits[r - WAIT_OBJECT_0] == app->iniWatch) { // the folder changed: settle, then look at the ini
            if(!FindNextChangeNotification(app->iniWatch)){
                FindCloseChangeNotification(app->iniWatch);
                app->iniWatch=INVALID_HANDLE_VALUE; // never spin on a still-signaled failed watcher
                Log(L"Configuration watcher stopped after a Windows error");
            }
            SetTimer(app->host, kIniTimer, kIniSettleMs, nullptr);
        }
        if (frame && r == WAIT_OBJECT_0) d.Frame(); // then fall through: glass commits its blur outline from queued messages, it must not wait a frame
        if (dash && r < WAIT_OBJECT_0 + n && waits[r - WAIT_OBJECT_0] == dash) d.BoardFrame();
        if (pill && (r == WAIT_TIMEOUT || (r < WAIT_OBJECT_0 + n && waits[r - WAIT_OBJECT_0] == pill))) d.DeskFrame();
        if (studio && r < WAIT_OBJECT_0 + n && waits[r - WAIT_OBJECT_0] == studio) d.StudioFrame();
        if (cap && r < WAIT_OBJECT_0 + n && waits[r - WAIT_OBJECT_0] == cap) d.CapFrame();
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) { // drain all queued input
            if (msg.message == WM_QUIT) return;
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
}

}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR args, int) {
    const bool quietLong = args && !wcscmp(args,L"--verify-idle-perf-long-quiet");
    verification::quietPerf=quietLong||(args && !wcscmp(args,L"--verify-idle-perf-quiet"));
    const bool perfLong = quietLong||(args && !wcscmp(args,L"--verify-idle-perf-long"));
    bool perfTest = perfLong || verification::quietPerf || (args && !wcscmp(args,L"--verify-idle-perf"));
    verification::perf=perfTest;
    if(perfTest)verification::perfStart=GetTickCount64();
    bool idleTest = perfTest || (args && !wcscmp(args, L"--verify-island"));
    bool shelfTest = args && !wcscmp(args, L"--verify-shelf");
    int shelfCheck = 0;
    bool verify = idleTest || shelfTest || (args && !wcscmp(args, L"--verify-window"));
    if (verify && !verification::Start()) return 5;
    HEAP_OPTIMIZE_RESOURCES_INFORMATION heap = {HEAP_OPTIMIZE_RESOURCES_CURRENT_VERSION, 0};
    HeapSetInformation(nullptr, HeapOptimizeResources, &heap, sizeof(heap)); // heaps hand freed memory back sooner
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2); // crisp on mixed dpi monitors
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL); // smoother animation under load
    const wchar_t* line = GetCommandLineW();
    if (!verify && sys::ApplyUpdate(line)) return 0; // the staged update putting itself in place: it starts the real copy and leaves
    bool boot = !verify && wcsstr(line, kBootArg) != nullptr;
    if (!verify && wcsstr(line, kLogonArg) && !StartupOn()) { // the logon task, after task manager's switch went off: nothing to start, and no task next time
        sys::LogonTask(L"Cove Preview", L"", L"", false);
        Sleep(kTaskGoneMs);
        return 0;
    }
    if (std::wstring act = toast::Action(line); !verify && !act.empty()) { // a notification's button: the copy that's running does it
        UINT cmd = act == L"snooze" ? tray::kSnooze : act == L"dismiss" ? tray::kDismiss : act == L"again" ? tray::kAgain : tray::kOpenPanel;
        if (HWND running = FindWindowW(L"CoveHost", nullptr)) {
            AllowSetForegroundWindow(ASFW_ANY); // the panel may come forward
            PostMessageW(running, WM_COMMAND, cmd, 0);
            return 0;
        }
        if (cmd != tray::kOpenPanel) return 0; // nothing running to snooze or start again: nothing to do
    }
    SetCurrentProcessExplicitAppUserModelID(toast::kAppId); // our notifications carry the start menu shortcut's name and icon
    HANDLE mutex = CreateMutexW(nullptr, FALSE, verify ? L"Local\\Cove.Preview.Check" : L"Local\\Cove.Native");
    if (!mutex || WaitForSingleObject(mutex, boot ? 0 : 3000) == WAIT_TIMEOUT) { // wait for old instance on restart, else bail; the second of the logon task and the startup entry just leaves, at once
        if (verify) return 3;
        if (HWND running = boot ? nullptr : FindWindowW(L"CoveHost", nullptr)) {
            DWORD pid = 0;
            GetWindowThreadProcessId(running, &pid);
            HANDLE proc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
            wchar_t current[MAX_PATH]{}, sibling[MAX_PATH]{};
            DWORD size = MAX_PATH;
            GetModuleFileNameW(nullptr, current, MAX_PATH);
            bool same = proc && QueryFullProcessImageNameW(proc, 0, sibling, &size) && !_wcsicmp(current, sibling);
            if (proc) CloseHandle(proc);
            if (same) PostMessageW(running, WM_COMMAND, tray::kWake, 0);
            else MessageBoxW(nullptr, L"Another copy of Cove is already running. Exit it from its tray icon, then open this build again. No settings or files have been changed.", L"Cove " APP_VER_W, MB_OK | MB_ICONINFORMATION);
        }
        return 0;
    }
    if (!verify && sys::HandOffUpdate(line)) { // an update staged before the last session ended: it goes in now, then starts us again
        ReleaseMutex(mutex);
        CloseHandle(mutex);
        return 0;
    }
    if (FAILED(OleInitialize(nullptr))) return 1; // an sta for wic and the shell, plus ole for the shelf's drag and drop
    SetUnhandledExceptionFilter(Crashed);

    App state;
    state.verifying = verify;
    app = &state;
    state.mutex = mutex;
    wchar_t exe[MAX_PATH];
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    state.exePath = exe;
    PathRemoveFileSpecW(exe);
    state.dir = verify ? verification::root : std::wstring(exe);
    state.cfgPath = state.dir + L"\\cove.ini";
    state.cfg = Config::Load(state.cfgPath);
    if (verify) state.cfg.hotKey = 0;
    for (const auto& w : state.cfg.warns) Log(w); // bad ini keys go to log
    wcscpy_s(crashLog, (state.dir + L"\\cove.log").c_str());
    Log(L"Start " APP_VER_W L", " + std::to_wstring(GetTickCount64() / 1000) + L" s after boot, " + state.exePath); // one line a launch: a start at sign-in that never showed still leaves this

    if (!Boot(L"Graphics initialisation", [&] { return gfx::Init(state.dir + L"\\fonts"); })) return 1; // shared d2d/dwrite factories + bundled fonts
    state.model = std::make_unique<Model>(state.cfg);
    state.model->onAppIconChanged=[&state]{if(state.host)PostMessageW(state.host,WM_APP_APPICON,0,0);};
    if (idleTest) state.model->pillAlways = 1;
    if (perfTest) {state.model->contextPin=1;state.model->pillDesk=1;} // isolated pinned-idle fixture
    bool made = Boot(L"Window creation", [&] {
        if (CreateHost(instance)) {
            state.drawer = std::make_unique<Drawer>(state.cfg, *state.model);
            if (state.drawer->Create(instance)) {
                app_icon::RefreshExisting(); // seed drawer/desktop-pill class icons before future monitor windows
                return true;
            }
        }
        state.drawer.reset(); // half made: down again, the next try starts clean
        DestroyHost();
        app->host = nullptr;
        return false;
    });
    if (!made) return 1;
    state.model->Start(state.drawer->Hwnd()); // background pollers post to drawer
    SyncTrayAccess();
    if (verify) {
        if (shelfTest) shelfCheck = state.drawer->VerifyShelf();
        else if (idleTest) state.drawer->Welcome();
        else state.drawer->Toggle();
        if (!SetTimer(state.host, 0xC019, perfLong ? 332000 : perfTest ? 38000 : idleTest ? 16000 : 3800, [](HWND h,UINT,UINT_PTR id,DWORD) {
            KillTimer(h,id);
            PostQuitMessage(0);
        })) PostQuitMessage(1);
    } else {
        if (StartupOn()) SyncBoot(), MarkBoot(), SyncLogon();
        if (!boot) state.drawer->Welcome();
        StartShortcut();
    }
    bool updated = !verify && sys::FinishUpdate(line);
    state.model->LoadNews(updated); // what's new: a card in the panel until it's put away
    if (updated) { // first run after a swap
        if (!state.model->quiet) state.drawer->SayUpdated(); // do not disturb: the tray still says so
        tray::SetUpdate(tray::Upd::Updated); // the tray says so too until the next check
    }
    state.iniTime = IniTime();
    state.iniWatch = FindFirstChangeNotificationW(state.dir.c_str(), FALSE, FILE_NOTIFY_CHANGE_LAST_WRITE); // edits to cove.ini apply live

    Run();
    verification::WritePerf();
    bool verified = !verify || (state.ticks>=3 && IsWindow(state.host) && IsWindow(state.drawer->Hwnd()));
    if (perfTest) {
        HWND pill=FindWindowW(L"CoveDeskPill",nullptr);DWORD owner=0;
        if(pill) GetWindowThreadProcessId(pill,&owner);
        verified=verified && pill && IsWindowVisible(pill) && owner==GetCurrentProcessId();
    }
    cove::UpdatePins(true);
    cove::Leave(*state.model);

    if (state.iniWatch != INVALID_HANDLE_VALUE) FindCloseChangeNotification(state.iniWatch);
    if (state.model->awake) sys::SetAwake(false); // restore normal sleep
    state.drawer.reset(); // drawer before model, it holds a ref
    state.model.reset();
    DestroyHost();
    gfx::Shutdown();
    if (state.mutex) { // before the wait: started again at once, the new copy finds its place free
        ReleaseMutex(state.mutex);
        CloseHandle(state.mutex);
    }
    sys::clip::WaitUnderway(kSavesWaitMs); // the key pressed and then quit: the clip is there. everything of ours is off the screen by now
    OleUninitialize();
    return verified ? shelfCheck : 4;
}
