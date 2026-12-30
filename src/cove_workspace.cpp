// Saved workspace entries are data. Only a manual, confirmed Open action can launch them.
#include "model.h"
#include "cove.h"
#include <shobjidl.h>
#include <shellapi.h>
#include <shlwapi.h>
#include <sstream>
namespace cove {
namespace {
using S = std::wstring;
S Key(int id) { return L"Cove.Workspace." + std::to_wstring(id); }
constexpr size_t Limit = 8;
bool Accept(const S &path) {
    if (path.size() < 4 || path.size() >= MAX_PATH || path[1] != L':' || path[2] != L'\\' ||
        path.find_first_of(L"\"\r\n|") != S::npos || path.find(L':', 2) != S::npos)
        return false;
    if (GetDriveTypeW(path.substr(0, 3).c_str()) != DRIVE_FIXED)
        return false;
    DWORD a = GetFileAttributesW(path.c_str());
    if (a == INVALID_FILE_ATTRIBUTES)
        return false;
    return (a & FILE_ATTRIBUTE_DIRECTORY) || !_wcsicmp(PathFindExtensionW(path.c_str()), L".exe");
}
S Choose(HWND h, bool folder) {
    ComPtr<IFileOpenDialog> picker;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&picker))))
        return {};
    DWORD flags = 0;
    picker->GetOptions(&flags);
    picker->SetOptions(flags | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST | FOS_DONTADDTORECENT |
                       (folder ? FOS_PICKFOLDERS : FOS_FILEMUSTEXIST));
    if (!folder) {
        COMDLG_FILTERSPEC spec = {L"Applications", L"*.exe"};
        picker->SetFileTypes(1, &spec);
    }
    picker->SetTitle(folder ? L"Choose a local workspace folder" : L"Choose an application");
    ComPtr<IShellItem> item;
    if (FAILED(picker->Show(h)) || FAILED(picker->GetResult(&item)))
        return {};
    PWSTR s = nullptr;
    if (FAILED(item->GetDisplayName(SIGDN_FILESYSPATH, &s)))
        return {};
    S result = s;
    CoTaskMemFree(s);
    return result;
}
} // namespace
void Workspace(Model &m, int id, int action) {
    if (id < 0 || id >= 4 || action < 0 || action > 3)
        return;
    S key = Key(id);
    auto data = sys::ReadText(key.c_str());
    std::wistringstream lines(data);
    std::vector<S> paths;
    for (S path; paths.size() < Limit && getline(lines, path);)
        if (!path.empty())
            paths.push_back(path);
    if (action < 2) {
        if (paths.size() >= Limit) {
            m.coveMessage = L"Eight items saved. Clear before adding more.";
            return;
        }
        auto item = Choose(m.notify, action == 1);
        if (item.empty())
            return;
        if (!Accept(item)) {
            m.coveMessage = L"Choose a local app or folder";
            return;
        }
        if (std::find(paths.begin(), paths.end(), item) == paths.end())
            paths.push_back(item);
        S saved;
        for (auto &path : paths)
            saved += path + L"\n";
        sys::SaveText(key.c_str(), saved);
        m.coveMessage = std::to_wstring(paths.size()) + L" workspace items saved";
        return;
    }
    if (paths.empty()) {
        m.coveMessage = L"Add an app or folder first";
        return;
    }
    S list = action == 2 ? L"Open these apps and folders?\n" : L"Remove these shortcuts from this scene?\n";
    for (auto &path : paths)
        list += L"\n" + path;
    if (MessageBoxW(m.notify, list.c_str(), L"Cove workspace", MB_YESNO | MB_DEFBUTTON2 | MB_TOPMOST | MB_ICONQUESTION) != IDYES)
        return;
    if (action == 3) {
        sys::SaveText(key.c_str(), L"");
        m.coveMessage = L"Workspace shortcuts cleared";
        return;
    }
    int opened = 0;
    for (auto &path : paths)
        if (Accept(path)) {
            auto result = ShellExecuteW(m.notify, L"open", path.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            if ((INT_PTR)result > 32)
                ++opened;
        }
    m.coveMessage = std::to_wstring(opened) + L" of " + std::to_wstring(paths.size()) + L" open requests accepted";
}
void PerformanceManager(Model& m, HWND owner, int action) {
    auto safe=[](const S& path){
        if(!trends::ValidExe(path)||GetDriveTypeW(path.substr(0,3).c_str())!=DRIVE_FIXED)return false;
        DWORD attr=GetFileAttributesW(path.c_str());
        if(attr==INVALID_FILE_ATTRIBUTES||(attr&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT)))return false;
        // A user-chosen .exe only, not a shell URI, shortcut, command, or network path.
        return true;
    };
    if(action==2){
        auto chosen=Choose(owner,false);
        if(chosen.empty())return;
        if(!safe(chosen)){m.coveMessage=L"Choose an existing local executable";return;}
        if(sys::TrySaveText(L"CovePerformanceManager",chosen))m.performanceManager=std::move(chosen);
        return;
    }
    if(action!=1)return;
    auto start=[](const S& path){
        STARTUPINFOW si{};si.cb=sizeof(si);PROCESS_INFORMATION pi{};
        const auto folder=path.substr(0,path.find_last_of(L'\\'));
        if(!CreateProcessW(path.c_str(),nullptr,nullptr,nullptr,FALSE,0,nullptr,folder.c_str(),&si,&pi))return false;
        CloseHandle(pi.hThread);CloseHandle(pi.hProcess);return true;
    };
    if(safe(m.performanceManager)&&start(m.performanceManager))return;
    wchar_t dir[MAX_PATH]{};UINT n=GetSystemDirectoryW(dir,MAX_PATH);
    if(n&&n<MAX_PATH-13)start(S(dir)+L"\\Taskmgr.exe");
}
} // namespace cove
