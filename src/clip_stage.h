#pragma once
#include "safe_file.h"

namespace clipstage {

// Media Foundation accepts a path, not an exclusively owned output handle.
// A newly created, pinned sibling directory gives each attempt its own path;
// never use a user's pre-existing "<clip>.part", even on a cancelled render.
class Output {
public:
    bool Begin(const std::wstring& target) { return stage.Begin(target + L".part"); }
    const std::wstring& Path() const { return stage.path; }
    bool Publish(const std::wstring& target) {
        auto h = Writable();
        LARGE_INTEGER size{};
        if (!h || !GetFileSizeEx(h.get(), &size) || size.QuadPart <= 0 ||
            !FlushFileBuffers(h.get()) || !safefile::Rename(h.get(), target)) return false;
        stage.path.clear();
        return true;
    }
    void Discard() {
        auto h = Writable();
        if (h && safefile::Dispose(h.get())) stage.path.clear();
    }
private:
    safefile::Stage stage;
    safefile::Handle Writable() {
        if (stage.path.empty()) return {};
        auto h = safefile::Open(stage.path, false, DELETE | GENERIC_WRITE);
        BY_HANDLE_FILE_INFORMATION info{};
        if (!h || !GetFileInformationByHandle(h.get(), &info) || info.nNumberOfLinks != 1) return {};
        return h;
    }
};

template <class Render>
bool Make(Output& output, const std::wstring& target, Render render, std::wstring& why) {
    if (!output.Begin(target)) return why = L"The clip folder couldn't be safely prepared", false;
    if (render(output.Path())) return true;
    output.Discard(); // actual staging only; nothing at the legacy .part path is touched
    return false;
}

inline bool Identify(HANDLE h, BY_HANDLE_FILE_INFORMATION& info) {
    return h && GetFileInformationByHandle(h, &info) && info.nNumberOfLinks == 1;
}

inline bool Same(const BY_HANDLE_FILE_INFORMATION& before, const BY_HANDLE_FILE_INFORMATION& after) {
    return before.dwVolumeSerialNumber == after.dwVolumeSerialNumber &&
        before.nFileIndexHigh == after.nFileIndexHigh && before.nFileIndexLow == after.nFileIndexLow &&
        before.nFileSizeHigh == after.nFileSizeHigh && before.nFileSizeLow == after.nFileSizeLow &&
        CompareFileTime(&before.ftLastWriteTime, &after.ftLastWriteTime) == 0;
}

inline bool Snapshot(const std::wstring& source, BY_HANDLE_FILE_INFORMATION& info) {
    auto h = safefile::Open(source, false, 0, FILE_SHARE_READ | FILE_SHARE_WRITE);
    return Identify(h.get(), info);
}

// The original is never overwritten by name. Preserve it beside the clip;
// recycling by path after a rename could race another application, and some
// volumes cannot recycle at all. Caller can offer Save as copy on failure.
inline bool Replace(Output& output, const std::wstring& source, const std::wstring& backup,
                    const BY_HANDLE_FILE_INFORMATION& expected) {
    auto original = safefile::Open(source, false, DELETE);
    BY_HANDLE_FILE_INFORMATION now{};
    if (!Identify(original.get(), now) || !Same(expected, now) ||
        !safefile::Rename(original.get(), backup)) return false;
    if (output.Publish(source)) return true;
    safefile::Rename(original.get(), source); // no overwrite: if name was taken, backup remains
    return false;
}
}
