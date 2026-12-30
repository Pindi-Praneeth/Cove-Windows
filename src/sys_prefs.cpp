#include "verification.h"
#include <algorithm>
#include "sys.h"

namespace sys {

namespace {
constexpr wchar_t kRegKey[] = L"Software\\CovePreview"; // HKCU settings root
}

bool ReadFlag(const wchar_t* name, bool fallback) {
    if (verification::Active()) return fallback;
    DWORD value = 0, size = sizeof(value);
    if (RegGetValueW(HKEY_CURRENT_USER, kRegKey, name, RRF_RT_REG_DWORD, nullptr, &value, &size) != ERROR_SUCCESS) // missing or wrong type
        return fallback;
    return value != 0;
}

std::wstring ClipText() {
    if (verification::Active()) return {};
    std::wstring out;
    if (!OpenClipboard(nullptr)) return out;
    if (HANDLE h = GetClipboardData(CF_UNICODETEXT)) {
        if (auto* p = static_cast<const wchar_t*>(GlobalLock(h))) {
            out.assign(p, wcsnlen(p, (std::min)(GlobalSize(h) / sizeof(wchar_t), size_t{96}))); // a color code is short, ignore the rest
            GlobalUnlock(h);
        }
    }
    CloseClipboard();
    return out;
}

int ReadNum(const wchar_t* name, int fallback) {
    if (verification::Active()) return fallback;
    DWORD value = 0, size = sizeof(value);
    if (RegGetValueW(HKEY_CURRENT_USER, kRegKey, name, RRF_RT_REG_DWORD, nullptr, &value, &size) != ERROR_SUCCESS) return fallback;
    return (int)value;
}

void SaveNum(const wchar_t* name, int v) {
    if (verification::Active()) return;
    DWORD value = (DWORD)v;
    RegSetKeyValueW(HKEY_CURRENT_USER, kRegKey, name, REG_DWORD, &value, sizeof(value)); // creates the key if missing
}

void SaveFlag(const wchar_t* name, bool on) { SaveNum(name, on ? 1 : 0); }

bool HasPrefs() {
    if (verification::Active()) return false;
    HKEY k;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRegKey, 0, KEY_READ, &k) != ERROR_SUCCESS) return false;
    DWORD values = 0;
    bool any = RegQueryInfoKeyW(k, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, &values, nullptr, nullptr, nullptr, nullptr) == ERROR_SUCCESS && values > 0;
    RegCloseKey(k);
    return any;
}

std::wstring ReadText(const wchar_t* name) {
    if (verification::Active()) return {};
    DWORD bytes = 0;
    if (RegGetValueW(HKEY_CURRENT_USER, kRegKey, name, RRF_RT_REG_SZ, nullptr, nullptr, &bytes) != ERROR_SUCCESS || bytes < sizeof(wchar_t)) return {};
    std::wstring out((bytes + sizeof(wchar_t) - 1) / sizeof(wchar_t), L'\0');
    DWORD bufBytes = (DWORD)(out.size() * sizeof(wchar_t));
    if (RegGetValueW(HKEY_CURRENT_USER, kRegKey, name, RRF_RT_REG_SZ, nullptr, out.data(), &bufBytes) != ERROR_SUCCESS) return {};
    out.resize(wcsnlen(out.c_str(), out.size()));
    return out;
}

void SaveText(const wchar_t* name, const std::wstring& value) {
    TrySaveText(name,value);
}
bool TrySaveText(const wchar_t* name, const std::wstring& value) {
    if (verification::Active()) return true;
    return RegSetKeyValueW(HKEY_CURRENT_USER, kRegKey, name, REG_SZ, value.c_str(), (DWORD)((value.size() + 1) * sizeof(wchar_t)))==ERROR_SUCCESS;
}

}
