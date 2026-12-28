#pragma once
#include <algorithm>
#include "filejob_impl.h"
#include "safe_file.h"

namespace sys::filejob {
// A Move retains the same source and destination handles through the delete
// decision. No reopening a name after the copy, even when it still looks right.
struct MoveEntry {
    std::wstring src, dst;
    safefile::Handle in, out;
    BY_HANDLE_FILE_INFORMATION info{};
    bool Directory() const { return (info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0; }
};

inline bool SingleStream(const MoveEntry& e) {
    DWORD flags = 0;
    if (!GetVolumeInformationByHandleW(e.in.get(), nullptr, 0, nullptr, nullptr, &flags, nullptr, 0)) return false;
    if (!(flags & FILE_NAMED_STREAMS)) return true;
    WIN32_FIND_STREAM_DATA data{};
    HANDLE streams = FindFirstStreamW(e.src.c_str(), FindStreamInfoStandard, &data, 0);
    if (streams == INVALID_HANDLE_VALUE) return e.Directory() && GetLastError() == ERROR_HANDLE_EOF;
    const bool plain = !wcscmp(data.cStreamName, L"::$DATA") &&
                       !FindNextStreamW(streams, &data) && GetLastError() == ERROR_HANDLE_EOF;
    FindClose(streams);
    return plain;
}

inline bool ScanMove(std::vector<MoveEntry>& plan, std::wstring src, std::wstring dst, FileJob::Run& r, unsigned depth = 0) {
    if (depth > 256 || r.Stop()) return false;
    DWORD attrs = GetFileAttributesW(src.c_str());
    if (attrs & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_READONLY | FILE_ATTRIBUTE_ENCRYPTED | FILE_ATTRIBUTE_OFFLINE)) return false;
    const bool folder = (attrs & FILE_ATTRIBUTE_DIRECTORY) != 0;
    auto h = safefile::Open(src, folder, DELETE | GENERIC_READ);
    BY_HANDLE_FILE_INFORMATION info{};
    if (!h || !GetFileInformationByHandle(h.get(), &info) || info.dwFileAttributes != attrs || (!folder && info.nNumberOfLinks != 1)) return false;
    plan.push_back({src, dst, std::move(h), {}, info});
    if (!SingleStream(plan.back())) return false;
    if (!folder) return true;
    WIN32_FIND_DATAW fd{};
    HANDLE find = FindFirstFileW((src + L"\\*").c_str(), &fd);
    if (find == INVALID_HANDLE_VALUE) return GetLastError() == ERROR_FILE_NOT_FOUND;
    bool ok = true;
    do {
        const std::wstring name = fd.cFileName;
        if (name == L"." || name == L"..") continue;
        if (!safefile::Component(name) || (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) ||
            !ScanMove(plan, src + L"\\" + name, dst + L"\\" + name, r, depth + 1)) {
            ok = false;
            break;
        }
    } while (FindNextFileW(find, &fd));
    ok = ok && GetLastError() == ERROR_NO_MORE_FILES;
    FindClose(find);
    return ok;
}

inline bool MoveAcross(const std::wstring& src, const std::wstring& dst, FileJob::Run& r) {
    safefile::Parents parents;
    std::vector<MoveEntry> plan;
    if (!parents.Pin(src) || !parents.Pin(dst) || !ScanMove(plan, src, dst, r)) {
        if (!r.Stop()) r.Fail(Leaf(src) + L": can't safely move this tree. Check links, streams and permissions");
        return false;
    }
    {
        std::lock_guard guard(r.lock);
        for (const auto& e : plan)
            if (!e.Directory()) r.st.total += (uint64_t(e.info.nFileSizeHigh) << 32) | e.info.nFileSizeLow;
    }
    std::vector<BYTE> block(1024 * 1024);
    auto incomplete = [&] {
        if (!r.Stop()) r.Fail(Leaf(src) + L": incomplete copy. Originals kept");
        return false;
    };
    for (auto& e : plan) {
        if (r.Stop()) return false;
        r.Doing(Leaf(e.src));
        if (e.Directory()) {
            if (!CreateDirectoryW(e.dst.c_str(), nullptr)) return incomplete();
            e.out = safefile::Open(e.dst, true, FILE_WRITE_ATTRIBUTES);
            if (!e.out) return incomplete();
            continue;
        }
        e.out = safefile::Own(CreateFileW(e.dst.c_str(), GENERIC_WRITE | DELETE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr));
        if (!e.out) return incomplete();
        uint64_t left = (uint64_t(e.info.nFileSizeHigh) << 32) | e.info.nFileSizeLow;
        while (left && !r.Stop()) {
            const DWORD want = DWORD((std::min)(left, uint64_t(block.size())));
            DWORD got = 0, put = 0;
            if (!ReadFile(e.in.get(), block.data(), want, &got, nullptr) || got != want ||
                !WriteFile(e.out.get(), block.data(), got, &put, nullptr) || put != got) break;
            left -= got;
            r.bytes += got;
            r.Tell();
        }
        if (left || !FlushFileBuffers(e.out.get())) {
            safefile::Dispose(e.out.get());
            return incomplete();
        }
    }
    // Recheck streams, attributes and lengths before committing any deletion.
    for (auto& e : plan) {
        BY_HANDLE_FILE_INFORMATION now{};
        if (r.Stop() || !SingleStream(e) || !GetFileInformationByHandle(e.in.get(), &now) ||
            now.nFileSizeLow != e.info.nFileSizeLow || now.nFileSizeHigh != e.info.nFileSizeHigh ||
            CompareFileTime(&now.ftLastWriteTime, &e.info.ftLastWriteTime) != 0) return incomplete();
        FILE_BASIC_INFO basic{};
        if (!GetFileInformationByHandleEx(e.in.get(), FileBasicInfo, &basic, sizeof(basic))) return incomplete();
        basic.FileAttributes &= FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM | FILE_ATTRIBUTE_ARCHIVE | FILE_ATTRIBUTE_NOT_CONTENT_INDEXED;
        if (!basic.FileAttributes) basic.FileAttributes = FILE_ATTRIBUTE_NORMAL;
        if (!SetFileInformationByHandle(e.out.get(), FileBasicInfo, &basic, sizeof(basic))) return incomplete();
    }
    if (r.Stop()) return false;
    for (auto i = plan.rbegin(); i != plan.rend(); ++i) {
        if (!safefile::Dispose(i->in.get()) || !CloseHandle(i->in.release())) {
            r.Fail(Leaf(src) + L": copied, but couldn't remove all originals. Check both locations");
            return false;
        }
    }
    return true;
}
}
