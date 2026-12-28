#pragma once
#include <windows.h>
#include <objbase.h>
#include <memory>
#include <string>
#include <vector>

namespace safefile {
struct Close {
    void operator()(HANDLE h) const { CloseHandle(h); }
};
using Handle = std::unique_ptr<void, Close>;
inline Handle Own(HANDLE h) { return Handle(h == INVALID_HANDLE_VALUE ? nullptr : h); }

inline bool Component(const std::wstring& part) {
    return !part.empty() && part.back() != L'.' && part.back() != L' ' &&
           part.find_first_of(L"\\/:*?\"<>|") == std::wstring::npos && part.find(L'\0') == std::wstring::npos;
}

inline Handle Open(const std::wstring& path, bool directory, DWORD access, DWORD share = FILE_SHARE_READ) {
    auto h = Own(CreateFileW(path.c_str(), access | FILE_READ_ATTRIBUTES, share, nullptr, OPEN_EXISTING,
                             FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
    BY_HANDLE_FILE_INFORMATION info{};
    if (!h || !GetFileInformationByHandle(h.get(), &info) || (info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) ||
        bool(info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != directory) return {};
    return h;
}

// Hold every component without delete sharing, from the drive root down. Never
// open a child by path before its parent has been checked and pinned.
struct Parents {
    std::vector<Handle> locks;
    bool Pin(const std::wstring& path, bool includeLeaf = false) {
        const size_t offset = path.starts_with(L"\\\\?\\") ? 4 : 0;
        if (path.size() < offset + 3 || path.compare(offset + 1, 2, L":\\") ||
            !((path[offset] >= L'A' && path[offset] <= L'Z') || (path[offset] >= L'a' && path[offset] <= L'z'))) return false;
        size_t pos = offset + 3;
        if (pos == path.size()) return includeLeaf;
        while (true) {
            const size_t end = path.find(L'\\', pos);
            if (!Component(path.substr(pos, end - pos))) return false;
            if (end == std::wstring::npos && !includeLeaf) return true;
            auto h = Open(path.substr(0, end), true, 0, FILE_SHARE_READ | FILE_SHARE_WRITE);
            if (!h) return false;
            locks.push_back(std::move(h));
            if (end == std::wstring::npos) return true;
            pos = end + 1;
        }
    }
};

inline bool Dispose(HANDLE h) {
    FILE_DISPOSITION_INFO info{TRUE};
    return SetFileInformationByHandle(h, FileDispositionInfo, &info, sizeof(info)) != FALSE;
}

inline bool Remove(const std::wstring& path, bool directory = false) {
    Parents parents;
    if (!parents.Pin(path)) return false;
    auto h = Open(path, directory, DELETE);
    return h && Dispose(h.get());
}

inline bool Rename(HANDLE h, const std::wstring& path, bool replace = false) {
    const size_t size = sizeof(FILE_RENAME_INFO) + path.size() * sizeof(wchar_t);
    std::vector<BYTE> storage(size);
    auto* info = reinterpret_cast<FILE_RENAME_INFO*>(storage.data());
    info->ReplaceIfExists = replace ? TRUE : FALSE;
    info->FileNameLength = DWORD(path.size() * sizeof(wchar_t));
    memcpy(info->FileName, path.data(), info->FileNameLength);
    return SetFileInformationByHandle(h, FileRenameInfo, info, DWORD(size)) != FALSE;
}

// Path-only codecs need their extension. Give each a fresh sibling directory,
// never the requested output. Publication is one no-replace rename by handle.
struct Stage {
    Parents parents;
    std::wstring target, folder, path;
    Handle dir;
    bool Begin(const std::wstring& dest) {
        if (!parents.Pin(dest)) return false;
        GUID id{};
        wchar_t token[40]{};
        if (FAILED(CoCreateGuid(&id)) || !StringFromGUID2(id, token, 40)) return false;
        target = dest;
        folder = dest.substr(0, dest.find_last_of(L'\\') + 1) + L".cove-" + token;
        if (!CreateDirectoryW(folder.c_str(), nullptr)) return false;
        dir = Open(folder, true, DELETE, FILE_SHARE_READ | FILE_SHARE_WRITE);
        if (!dir) return false;
        path = folder + dest.substr(dest.find_last_of(L'\\'));
        return true;
    }
    bool Publish() {
        auto h = Open(path, false, DELETE | GENERIC_WRITE);
        LARGE_INTEGER size{};
        if (!h || !GetFileSizeEx(h.get(), &size) || size.QuadPart <= 0 ||
            !FlushFileBuffers(h.get()) || !Rename(h.get(), target)) return false;
        path.clear();
        return true;
    }
    ~Stage() {
        if (dir) Dispose(dir.get()); // only if empty. Leave unfinished media for recovery.
    }
};

inline bool Write(const std::wstring& path, const std::string& bytes, bool replace = false) {
    Parents parents;
    if (!parents.Pin(path)) return false;
    GUID id{};
    wchar_t token[40]{};
    if (FAILED(CoCreateGuid(&id)) || !StringFromGUID2(id, token, 40)) return false;
    const auto temp = path.substr(0, path.find_last_of(L'\\') + 1) + L".cove-" + token + L".tmp";
    auto h = Own(CreateFileW(temp.c_str(), GENERIC_WRITE | DELETE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr));
    if (!h) return false;
    DWORD wrote = 0;
    if (WriteFile(h.get(), bytes.data(), DWORD(bytes.size()), &wrote, nullptr) && wrote == bytes.size() &&
        FlushFileBuffers(h.get()) && Rename(h.get(), path, replace)) return true;
    Dispose(h.get());
    return false;
}
}
