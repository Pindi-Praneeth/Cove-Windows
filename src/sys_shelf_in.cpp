// What lands on the shelf: drops onto the island, and, only while the setting is on, whatever is copied anywhere.
// The clipboard is heard about from windows, never polled, and content marked private or our own copies are left alone.
#include "shelf_impl.h"
#include "safe_file.h"
#include "shelf_provenance.h"
#include "shelf_copied_page.h"
#include "verification.h"

#include <ole2.h>
#include <appmodel.h>
#include <shellapi.h>
#include <shldisp.h>
#include <shlobj.h>

#include <wrl/client.h>

#include <algorithm>
#include <cwchar>
#include <cwctype>
#include <thread>

using Microsoft::WRL::ComPtr;

namespace sys {

namespace {

constexpr UINT kReadCopiedPage = WM_APP + 12;
CLIPFORMAT HtmlFormat() {
    static const auto format = static_cast<CLIPFORMAT>(RegisterClipboardFormatW(L"HTML Format"));
    return format;
}
constexpr size_t kDropMax = Shelf::kStackMax; // files from one drop: one card
constexpr size_t kPicturesMax = 10; // pictures taken as bytes at once, in memory; more are written out as they come
constexpr size_t kGroupMax = 4u << 20; // the list of a drag's files: room for kDropMax of them
constexpr DWORD kPieceBytes = 1u << 20; // a file that's only data is copied this much at a time
constexpr uint64_t kWaitMax = 64ull << 20; // copied while the source waits: past this it must be able to hand over on its own time
constexpr size_t kNameLen = 120; // a name from outside, at most: the path stays under the old limit
constexpr int kNameTries = 999;
constexpr wchar_t kNoHand[] = L"That app doesn't hand over the file";
constexpr UINT kClipDelayMs = 120; // the copying app finishes writing every format first
constexpr UINT kClipRetryMs = 60;
constexpr int kClipTries = 5; // another app holds the clipboard open: a few short tries, never a wait on the ui thread
constexpr wchar_t kClass[] = L"CoveShelf";

FORMATETC Fmt(CLIPFORMAT cf, LONG index = -1, DWORD tymed = TYMED_HGLOBAL) { return {cf, nullptr, DVASPECT_CONTENT, index, tymed}; }

CLIPFORMAT Reg(const wchar_t* name) { return (CLIPFORMAT)RegisterClipboardFormatW(name); }

struct Formats { // registered once, the first time they're needed
    CLIPFORMAT png, url, group, contents, exclude, history, cloud, ignore, zone, untrusted;
    static const Formats& Get() {
        static const Formats f{Reg(L"PNG"), Reg(CFSTR_INETURLW), Reg(CFSTR_FILEDESCRIPTORW), Reg(CFSTR_FILECONTENTS),
                               Reg(L"ExcludeClipboardContentFromMonitorProcessing"), Reg(L"CanIncludeInClipboardHistory"),
                               Reg(L"CanUploadToCloudClipboard"), Reg(L"Clipboard Viewer Ignore"),
                               Reg(CFSTR_ZONEIDENTIFIER), Reg(CFSTR_UNTRUSTEDDRAGDROP)};
        return f;
    }
};

bool Has(IDataObject* d, CLIPFORMAT cf) {
    FORMATETC fe = Fmt(cf);
    return cf && d->QueryGetData(&fe) == S_OK;
}

bool Bytes(IDataObject* d, CLIPFORMAT cf, LONG index, std::string& out, size_t max, bool cut = false) { // a format's bytes, from memory or a stream; cut: a longer one keeps its start
    FORMATETC fe = Fmt(cf, index, TYMED_HGLOBAL | TYMED_ISTREAM);
    STGMEDIUM m{};
    if (!cf || FAILED(d->GetData(&fe, &m))) return false;
    bool ok = false;
    if (m.tymed == TYMED_HGLOBAL && m.hGlobal) {
        size_t n = GlobalSize(m.hGlobal);
        if (cut) n = (std::min)(n, max);
        if (const void* p = n && n <= max ? GlobalLock(m.hGlobal) : nullptr) {
            out.assign((const char*)p, n);
            GlobalUnlock(m.hGlobal);
            ok = true;
        }
    } else if (m.tymed == TYMED_ISTREAM && m.pstm) {
        char buf[64 * 1024];
        ULONG got = 0;
        bool over = false;
        out.clear();
        while (!over && SUCCEEDED(m.pstm->Read(buf, sizeof(buf), &got)) && got > 0) {
            over = got > max - out.size();
            if (!over || cut) out.append(buf, (std::min)((size_t)got, max - out.size()));
        }
        ok = !out.empty() && (over ? cut : got == 0); // read to the end, or cut off at the cap on purpose
    }
    ReleaseStgMedium(&m);
    return ok;
}

bool Flag(IDataObject* d, CLIPFORMAT cf, DWORD& v) {
    std::string b;
    if (!Bytes(d, cf, -1, b, 64) || b.size() < sizeof(DWORD)) return false;
    memcpy(&v, b.data(), sizeof(v));
    return true;
}

bool Private(IDataObject* d) { // the copying app asked for it not to be kept: password fields, managers, private windows
    const Formats& f = Formats::Get();
    DWORD v = 1;
    return Has(d, f.exclude) || Has(d, f.ignore) || (Flag(d, f.history, v) && v == 0) || (Flag(d, f.cloud, v) && v == 0);
}

std::wstring ClipboardSource(std::wstring* imagePath=nullptr,std::wstring* packageId=nullptr) {
    // The owner HWND/PID is the sole source evidence. Never infer from the
    // foreground app, window title or file/image/link content.
    const HWND owner=GetClipboardOwner();
    DWORD pid=0;
    if(owner)GetWindowThreadProcessId(owner,&pid);
    if(!pid||pid==GetCurrentProcessId())return {};
    HANDLE process=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,pid);
    if(!process)return {};
    wchar_t path[32768];
    DWORD count=static_cast<DWORD>(sizeof(path)/sizeof(path[0]));
    std::wstring source;
    if(QueryFullProcessImageNameW(process,0,path,&count)){
        source=shelfmeta::OwnerSourceFromPath(std::wstring(path,count));
        if(imagePath)*imagePath=std::wstring(path,count);
    }
    // Package metadata only supplies a small exact known-app fallback when
    // the process basename is missing; never store the raw package/path.
    if(source.empty()||packageId){
        wchar_t family[256]{};UINT32 length=256;
        if(GetPackageFamilyName(process,&length,family)==ERROR_SUCCESS&&length>0&&length<=256){
            const std::wstring verifiedFamily(family,length-1);
            if(source.empty())source=shelfmeta::PackageSource(verifiedFamily);
            if(packageId){
                wchar_t id[513]{};UINT32 idLength=513;
                if(GetApplicationUserModelId(process,&idLength,id)==ERROR_SUCCESS&&idLength>0&&idLength<=513&&
                   shelfmeta::PackageOwnerId(verifiedFamily,std::wstring_view(id,idLength-1)))
                    *packageId=std::wstring(id,idLength-1);
            }
        }
    }
    DWORD afterPid=0;
    const HWND after=GetClipboardOwner();
    if(after==owner)GetWindowThreadProcessId(after,&afterPid);
    if(after!=owner||afterPid!=pid||GetProcessId(process)!=pid){source.clear();if(imagePath)imagePath->clear();if(packageId)packageId->clear();}
    CloseHandle(process);
    return source;
}

std::wstring Stamp() { // an image that came as bytes gets a name of when it came
    SYSTEMTIME t;
    GetLocalTime(&t);
    wchar_t buf[48];
    swprintf_s(buf, L"Image %04u-%02u-%02u %02u%02u%02u.png", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
    return buf;
}

std::wstring SafeName(std::wstring name) { // a name some app made up, as a plain file name: no path, no other stream, no device
    if (size_t cut = name.find_last_of(L"\\/"); cut != std::wstring::npos) name.erase(0, cut + 1);
    for (wchar_t& c : name)
        if (c < 32 || wcschr(L"<>:\"|?*", c)) c = L'_'; // a colon would name another stream of the file
    if (name.size() > kNameLen) {
        size_t dot = name.find_last_of(L'.');
        std::wstring ext = dot == std::wstring::npos || name.size() - dot > kNameLen / 4 ? L"" : name.substr(dot);
        name = name.substr(0, kNameLen - ext.size()) + ext;
    }
    while (!name.empty() && (name.back() == L'.' || name.back() == L' ')) name.pop_back(); // windows drops these: "..", too, ends here
    while (!name.empty() && name.front() == L' ') name.erase(name.begin());
    if (name.empty()) return L"File";
    std::wstring stem = name.substr(0, name.find(L'.'));
    while (!stem.empty() && stem.back() == L' ') stem.pop_back();
    for (wchar_t& c : stem) c = (wchar_t)towupper(c);
    bool port = stem.size() == 4 && (stem.compare(0, 3, L"COM") == 0 || stem.compare(0, 3, L"LPT") == 0) && wcschr(L"0123456789\u00B9\u00B2\u00B3", stem[3]);
    bool device = port || stem == L"CON" || stem == L"PRN" || stem == L"AUX" || stem == L"NUL" || stem == L"CONIN$" || stem == L"CONOUT$"; // whatever follows the dot
    return device ? L"_" + name : name;
}

std::wstring NewDir() { // a folder for one drop, named for when: a card says which folder its file is in
    std::wstring base = shelfio::FilesDir();
    if (base.empty()) return L"";
    SHCreateDirectoryExW(nullptr, base.c_str(), nullptr);
    SYSTEMTIME t;
    GetLocalTime(&t);
    wchar_t leaf[48];
    swprintf_s(leaf, L"\\Dropped %04u-%02u-%02u %02u%02u%02u", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
    for (int i = 1; i <= kNameTries; ++i) {
        std::wstring dir = base + leaf + (i > 1 ? L" " + std::to_wstring(i) : L"");
        if (CreateDirectoryW(dir.c_str(), nullptr)) return dir;
        if (GetLastError() != ERROR_ALREADY_EXISTS) break;
    }
    return L"";
}

HANDLE Create(const std::wstring& dir, const std::wstring& name, std::wstring& path) { // name, or name (2): two folders of a zip may hold the same one
    size_t dot = name.find_last_of(L'.');
    std::wstring stem = name.substr(0, dot), ext = dot == std::wstring::npos ? L"" : name.substr(dot);
    path = dir + L"\\" + name;
    for (int i = 2; i <= kNameTries; ++i) {
        HANDLE f = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (f != INVALID_HANDLE_VALUE || GetLastError() != ERROR_FILE_EXISTS) return f;
        path = dir + L"\\" + stem + L" (" + std::to_wstring(i) + L")" + ext;
    }
    return INVALID_HANDLE_VALUE;
}

bool Put(HANDLE f, const void* p, DWORD n) {
    DWORD put = 0;
    return WriteFile(f, p, n, &put, nullptr) && put == n;
}

bool Stream(IStream* in, HANDLE f, uint64_t& room, const std::atomic<bool>& quit, uint64_t& total) {
    in->Seek({}, STREAM_SEEK_SET, nullptr); // some hand it over where they stopped writing; one that can't seek is at its start
    std::vector<char> buf(kPieceBytes);
    for (;;) {
        ULONG got = 0;
        if (quit || FAILED(in->Read(buf.data(), kPieceBytes, &got))) return false;
        if (!got) return true;
        if (got > room || !Put(f, buf.data(), got)) return false;
        room -= got;
        total += got;
    }
}

bool Block(HGLOBAL mem, const Shelf::Work::Piece& e, HANDLE f, uint64_t& room, uint64_t& total) {
    uint64_t n = GlobalSize(mem);
    if (e.sized) n = (std::min)(n, e.size); // windows rounds a block up
    const char* p = n && n <= room ? (const char*)GlobalLock(mem) : nullptr;
    if (!p) return false;
    bool ok = true;
    for (uint64_t at = 0; ok && at < n; at += kPieceBytes) ok = Put(f, p + at, (DWORD)(std::min)((uint64_t)kPieceBytes, n - at));
    GlobalUnlock(mem);
    room -= n;
    total = n;
    return ok;
}

bool Compound(IStorage* in, const std::wstring& path) { // a mail message: windows writes the file itself
    ComPtr<IStorage> out;
    return SUCCEEDED(StgCreateStorageEx(path.c_str(), STGM_CREATE | STGM_READWRITE | STGM_SHARE_EXCLUSIVE, STGFMT_DOCFILE, 0, nullptr, nullptr, IID_PPV_ARGS(&out))) &&
           SUCCEEDED(in->CopyTo(0, nullptr, nullptr, out.Get())) && SUCCEEDED(out->Commit(STGC_DEFAULT));
}

bool Pull(IDataObject* d, const Shelf::Work::Piece& e, const std::wstring& dir, uint64_t& room, const std::atomic<bool>& quit, std::wstring& path) { // one file out of the drag, or nothing left of it
    FORMATETC fe = Fmt(Formats::Get().contents, e.index, TYMED_ISTREAM | TYMED_HGLOBAL | TYMED_ISTORAGE);
    STGMEDIUM m{};
    if (FAILED(d->GetData(&fe, &m))) return false;
    bool ok = false;
    HANDLE f = Create(dir, e.name, path);
    if (f != INVALID_HANDLE_VALUE) {
        uint64_t total = 0;
        if (m.tymed == TYMED_ISTREAM && m.pstm) ok = Stream(m.pstm, f, room, quit, total);
        else if (m.tymed == TYMED_HGLOBAL && m.hGlobal) ok = Block(m.hGlobal, e, f, room, total);
        ok = ok && FlushFileBuffers(f); // really on the disk before a card says it's kept
        CloseHandle(f);
        if (m.tymed == TYMED_ISTORAGE && m.pstg) ok = Compound(m.pstg, path);
        else if (ok && !total) ok = e.sized && !e.size; // nothing came, though something should have
        if (!ok) safefile::Remove(path);
    }
    ReleaseStgMedium(&m);
    return ok;
}

void MarkZone(const std::wstring& path, DWORD zone) { // came from the internet: windows keeps warning about it
    HANDLE f = CreateFileW((path + L":Zone.Identifier").c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return; // not ntfs
    std::string s = "[ZoneTransfer]\r\nZoneId=" + std::to_string(zone) + "\r\n";
    Put(f, s.data(), (DWORD)s.size());
    CloseHandle(f);
}

DWORD Zone(IDataObject* d) { // where the source says its files are from, 0 when it doesn't
    constexpr DWORD kInternet = 3, kLast = 4;
    DWORD v = 0;
    if (Flag(d, Formats::Get().zone, v) && v > 0 && v <= kLast) return v;
    return Flag(d, Formats::Get().untrusted, v) && v ? kInternet : 0;
}

struct Brought {
    std::vector<std::wstring> paths;
    std::wstring news; // what didn't come
};

Brought Bring(IDataObject* d, const std::vector<Shelf::Work::Piece>& pieces, uint64_t room, const std::atomic<bool>& quit) {
    Brought b;
    std::wstring dir = NewDir();
    safefile::Parents pinned;
    if (!pinned.Pin(dir, true)) return b;
    DWORD zone = Zone(d);
    for (const auto& e : pieces) {
        if (dir.empty() || quit) break;
        std::wstring path;
        if (!Pull(d, e, dir, room, quit, path)) continue;
        if (zone) MarkZone(path, zone);
        shelfio::Remember(path);
        b.paths.push_back(std::move(path));
    }
    if (quit) { // no card will hold them any more, and they aren't encrypted
        for (const auto& p : b.paths) shelfio::DiscardCreated(p);
        b.paths.clear();
    }
    if (b.paths.empty()) {
        pinned.locks.clear();
        if (!dir.empty()) safefile::Remove(dir, true);
        b.news = kNoHand;
    } else if (size_t left = pieces.size() - b.paths.size()) {
        b.news = std::to_wstring(left) + (left == 1 ? L" file didn't come over" : L" files didn't come over");
    }
    return b;
}

bool BringLater(IDataObject* d, const std::vector<Shelf::Work::Piece>& pieces, const std::shared_ptr<Shelf::Work>& w, const std::wstring& sourceApp) { // on a worker, the source free to go on; false when it can't do that
    ComPtr<IDataObjectAsyncCapability> later;
    BOOL able = FALSE;
    if (FAILED(d->QueryInterface(IID_PPV_ARGS(&later))) || FAILED(later->GetAsyncMode(&able)) || !able) return false;
    ComPtr<IStream> pass;
    if (FAILED(CoMarshalInterThreadInterfaceInStream(__uuidof(IDataObject), d, &pass))) return false;
    auto undo = [&] {
        pass->Seek({}, STREAM_SEEK_SET, nullptr);
        CoReleaseMarshalData(pass.Get());
    };
    if (FAILED(later->StartOperation(nullptr))) {
        undo();
        return false;
    }
    IStream* raw = pass.Get();
    raw->AddRef(); // the worker's share
    try {
        std::thread([w, pieces, raw, sourceApp] {
            HRESULT co = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
            SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
            Brought b;
            b.news = kNoHand;
            {
                ComPtr<IDataObject> data;
                if (SUCCEEDED(CoGetInterfaceAndReleaseStream(raw, IID_PPV_ARGS(&data))) && data) {
                    b = Bring(data.Get(), pieces, UINT64_MAX, w->quit);
                    ComPtr<IDataObjectAsyncCapability> end;
                    if (SUCCEEDED(data.As(&end))) end->EndOperation(b.paths.empty() ? E_FAIL : S_OK, nullptr, b.paths.empty() ? DROPEFFECT_NONE : DROPEFFECT_COPY);
                }
            }
            if (SUCCEEDED(co)) CoUninitialize();
            std::lock_guard<std::mutex> g(w->lock);
            Shelf::Work::Stored s;
            s.paths = std::move(b.paths);
            s.sourceApp = sourceApp;
            s.news = std::move(b.news);
            w->stored.push_back(std::move(s));
            if (w->notify) PostMessageW(w->notify, w->msg, 0, 0);
        }).detach();
    } catch (...) {
        raw->Release();
        undo();
        later->EndOperation(E_FAIL, nullptr, DROPEFFECT_NONE);
        OutputDebugStringW(L"[shelf] no thread to copy a drag's files\n");
        return false;
    }
    return true;
}

bool JustLink(IDataObject* d, const std::vector<Shelf::Work::Piece>& pieces) { // a link out of a browser offers a .url file beside the address: the address is the better card
    if (pieces.size() != 1 || pieces[0].name.size() < 4 || _wcsicmp(pieces[0].name.c_str() + pieces[0].name.size() - 4, L".url") != 0) return false;
    return Has(d, Formats::Get().url) || Has(d, CF_UNICODETEXT);
}

void Pieces(IDataObject* d, Shelf::Haul& h) { // files sent as data: a few pictures at once, anything else left to be copied out, and only from a drop
    const Formats& f = Formats::Get();
    std::string group;
    if (!Bytes(d, f.group, -1, group, kGroupMax) || group.size() < sizeof(FILEGROUPDESCRIPTORW)) return;
    const auto* g = reinterpret_cast<const FILEGROUPDESCRIPTORW*>(group.data());
    UINT n = (std::min)(g->cItems, (UINT)((group.size() - sizeof(UINT)) / sizeof(FILEDESCRIPTORW))); // never past what was really sent
    std::vector<Shelf::Work::Piece> all, pics;
    for (UINT i = 0; i < n; ++i) {
        const FILEDESCRIPTORW& fd = g->fgd[i];
        if ((fd.dwFlags & FD_ATTRIBUTES) && (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) continue; // the files in it are in the list too
        if (all.size() == kDropMax) {
            h.news = L"Only the first " + std::to_wstring(kDropMax) + L" files were kept";
            break;
        }
        Shelf::Work::Piece e;
        e.index = (LONG)i;
        e.name = SafeName(std::wstring(fd.cFileName, wcsnlen(fd.cFileName, MAX_PATH)));
        e.sized = (fd.dwFlags & FD_FILESIZE) != 0;
        e.size = (uint64_t)fd.nFileSizeHigh << 32 | fd.nFileSizeLow;
        if (shelfkind::IsImageName(e.name) && pics.size() < kPicturesMax) pics.push_back(e);
        all.push_back(std::move(e));
    }
    if (all.empty()) return;
    if (pics.size() == all.size() || !h.tell) {
        for (const auto& e : pics) { // a picture dragged out of a web page
            Shelf::Work::Img img{e.name, {}, false};
            if (Bytes(d, f.contents, e.index, img.bytes, shelfio::kImageMax)) h.images.push_back(std::move(img));
        }
        if (h.images.size() == pics.size() || !h.tell) return;
        h.images.clear(); // one is too big for that, or wouldn't come: all of them as files
    }
    if (!JustLink(d, all)) h.pieces = std::move(all);
}

void Read(IDataObject* d, Shelf::Haul& h, bool sent = true) { // files win, then files sent as data, then text, then a bare bitmap; sent: those too
    const Formats& f = Formats::Get();
    FORMATETC drop = Fmt(CF_HDROP);
    STGMEDIUM m{};
    if (SUCCEEDED(d->GetData(&drop, &m))) {
        if (auto hd = static_cast<HDROP>(GlobalLock(m.hGlobal))) {
            UINT all = DragQueryFileW(hd, 0xFFFFFFFF, nullptr, 0), n = (std::min)(all, (UINT)kDropMax);
            if (n < all) h.news = L"Only the first " + std::to_wstring(kDropMax) + L" files were kept";
            for (UINT i = 0; i < n; ++i) {
                UINT len = DragQueryFileW(hd, i, nullptr, 0);
                std::wstring path(len, L'\0');
                if (len && DragQueryFileW(hd, i, path.data(), len + 1) == len) h.files.push_back(std::move(path));
            }
            GlobalUnlock(m.hGlobal);
        }
        ReleaseStgMedium(&m);
        if (!h.files.empty()) return;
    }
    if (sent) Pieces(d, h);
    if (!h.images.empty() || !h.pieces.empty()) return;
    std::string text;
    constexpr size_t kTextBytes = (shelfio::kTextMax + 1) * sizeof(wchar_t); // one more than is kept tells whether it went on
    if (Bytes(d, CF_UNICODETEXT, -1, text, kTextBytes, true) || Bytes(d, f.url, -1, text, kTextBytes, true)) {
        const auto* p = reinterpret_cast<const wchar_t*>(text.data());
        h.text.assign(p, wcsnlen(p, text.size() / sizeof(wchar_t)));
        SecureZeroMemory(text.data(), text.size());
        if (h.text.size() > shelfio::kTextMax) {
            h.cut = true;
            h.text.resize(IS_HIGH_SURROGATE(h.text[shelfio::kTextMax - 1]) ? shelfio::kTextMax - 1 : shelfio::kTextMax);
        }
        if (h.text.find_first_not_of(L" \t\r\n") != std::wstring::npos) {
            // A plain image URI plus real bitmap bytes is explicit image evidence;
            // ordinary links/text stay canonical. Retain original URI until worker
            // validates the image: corruption or disk failure falls back to link.
            if(h.cut||!shelfmeta::ImageUri(h.text))return;
            Shelf::Work::Img image{Stamp(),{},false,true};
            if(Bytes(d,f.png,-1,image.bytes,shelfio::kImageMax)&&shelfmeta::BoundedRaster(image.bytes,false)){
                h.images.push_back(std::move(image));return;
            }
            image.bytes.clear();
            image.dib=true;
            if((Bytes(d,CF_DIBV5,-1,image.bytes,shelfio::kImageMax)&&shelfmeta::BoundedRaster(image.bytes,true))||
               (Bytes(d,CF_DIB,-1,image.bytes,shelfio::kImageMax)&&shelfmeta::BoundedRaster(image.bytes,true)))
                h.images.push_back(std::move(image));
            return;
        }
        h.text.clear();
    }
    Shelf::Work::Img img{Stamp(), {}, false};
    if (!Bytes(d, f.png, -1, img.bytes, shelfio::kImageMax)) {
        img.dib = Bytes(d, CF_DIBV5, -1, img.bytes, shelfio::kImageMax) || Bytes(d, CF_DIB, -1, img.bytes, shelfio::kImageMax); // made into a png by the worker
        if (!img.dib) return;
    }
    h.images.push_back(std::move(img));
}

}

bool Shelf::Accepts(IDataObject* d) {
    if (!d) return false;
    const Formats& f = Formats::Get();
    return Has(d, CF_HDROP) || Has(d, CF_UNICODETEXT) || Has(d, f.url) || Has(d, f.group) || Has(d, f.png) || Has(d, CF_DIBV5) || Has(d, CF_DIB);
}

Shelf::DragContext Shelf::ObserveDragContext() {
    DragContext context;
    if(verification::Active())return context; // test a synthetic drop without inspecting the runner foreground
    HWND window=GetForegroundWindow();DWORD pid=0;
    if(window)GetWindowThreadProcessId(window,&pid);
    if(!pid||pid==GetCurrentProcessId())return context;
    HANDLE process=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,pid);
    if(!process)return context;
    wchar_t path[32768];DWORD size=static_cast<DWORD>(sizeof(path)/sizeof(path[0]));
    std::wstring app;
    if(QueryFullProcessImageNameW(process,0,path,&size))app=shelfmeta::OwnerSourceFromPath(std::wstring(path,size));
    DWORD afterPid=0;const HWND after=GetForegroundWindow();
    if(after==window)GetWindowThreadProcessId(after,&afterPid);
    if(after==window&&afterPid==pid&&GetProcessId(process)==pid&&!app.empty()&&!shelfmeta::PrivateApp(app))
        context={window,pid,std::move(app)};
    CloseHandle(process);
    return context;
}

bool Shelf::Add(IDataObject* d,const DragContext& entry) {
    if (!d) return false;
    Haul h;
    h.tell = true;
    const auto release=ObserveDragContext();
    h.sourceApp=shelfmeta::DropSource(entry.app,release.app,entry.pid&&entry.pid==release.pid&&entry.window==release.window);
    Read(d, h);
    news = std::move(h.news);
    if (!h.pieces.empty()) {
        if (!turn) return false;
        if (BringLater(d, h.pieces, work, h.sourceApp)) { // its card lands when it's here
            if (news.empty()) news = L"Bringing it over";
            return true;
        }
        uint64_t known = 0;
        for (const auto& e : h.pieces) known += e.sized ? (std::min)(e.size, kWaitMax + 1) : 0;
        Brought b;
        if (known <= kWaitMax) b = Bring(d, h.pieces, kWaitMax, work->quit);
        bool pictures = std::all_of(h.pieces.begin(), h.pieces.end(), [](const Work::Piece& e) { return shelfkind::IsImageName(e.name); });
        if (b.paths.empty() && pictures) Read(d, h, false); // a web picture that wouldn't come: its address, as ever
        else if (!b.news.empty()) news = std::move(b.news);
        h.files = std::move(b.paths);
        if (h.files.empty() && h.text.empty() && h.images.empty()) {
            news = kNoHand;
            return false;
        }
    }
    if (h.cut) news = L"Only the first 16 MB was kept";
    if (Land(h)) return true;
    if (news.empty()) news = L"Nothing in there to keep";
    return false;
}

void Shelf::OnClip() {
    InvalidateCopiedPage();
    if(!listening)return; // a queued notification after disable must not read
    clipTries = 0;
    // Observe metadata before debounce/OLE delayed rendering can destroy a
    // short-lived owner. Keep one bounded basename, only while opted in.
    const DWORD sequence=listening?GetClipboardSequenceNumber():0;
    if(!shelfcue::NewSequence(sequence,resumeSequence))return;
    if(sequence!=clipSourceSeq){
        clipSourceSeq=sequence;clipSourceApp.clear();
        if(sequence&&sequence!=ownSeq)clipSourceApp=ClipboardSource();
        if(sequence!=GetClipboardSequenceNumber()){clipSourceSeq=0;clipSourceApp.clear();}
    }
    if (clipWnd) SetTimer(clipWnd, shelfio::kClipTimer, kClipDelayMs, nullptr); // a burst of notices is one read
}

bool Shelf::OwnClip() { return (ownSeq && GetClipboardSequenceNumber() == ownSeq) || shelfio::Promised(); } // a promised picture moves the number on when it's handed over

void Shelf::MarkOwn() { ownSeq = GetClipboardSequenceNumber(); InvalidateCopiedPage(); }

void Shelf::ReadClip() {
    if (!listening || OwnClip()) return; // switched off meanwhile, or it's what the shelf just copied: never read back as new
    // Capture the sequence before obtaining the IDataObject, not after opening
    // the owner's process; if a producer changes the clipboard, don't combine
    // its identity with the previous payload.
    const uint64_t epoch=captureEpoch;
    const DWORD sequence=GetClipboardSequenceNumber();
    if(!shelfcue::NewSequence(sequence,resumeSequence))return;
    // Take source before touching OLE; notification evidence is bound to this
    // same sequence, and a mismatched/new event cannot reuse it.
    auto source=shelfmeta::SequenceOwner(sequence,clipSourceSeq,clipSourceApp,[](){return ClipboardSource();});
    if(sequence!=GetClipboardSequenceNumber()||shelfmeta::PrivateApp(source))return;
    ComPtr<IDataObject> d;
    if (FAILED(OleGetClipboard(&d)) || !d) {
        if (++clipTries < kClipTries) SetTimer(clipWnd, shelfio::kClipTimer, kClipRetryMs, nullptr);
        return;
    }
    if(sequence!=GetClipboardSequenceNumber()||Private(d.Get()))return;
    Haul h;
    h.sourceApp=std::move(source);
    if(sequence!=GetClipboardSequenceNumber())return;
    // Don't retain completed-event identity after this read; a retry always
    // uses matching notification data or a fresh owner observation.
    clipSourceSeq=0;clipSourceApp.clear();
    Read(d.Get(), h); // files that are only data stay with their app: a copy nobody dropped here isn't worth the wait
    d.Reset(); // the clipboard is let go before anything is written
    // When a clipboard changes during a delayed read, don't misattribute it.
    if(sequence!=GetClipboardSequenceNumber()||!listening||!opts.capture||epoch!=captureEpoch){
        if(!h.text.empty())SecureZeroMemory(h.text.data(),h.text.size()*sizeof(wchar_t));
        return;
    }
    if(shelfmeta::LooksSensitive(h.text)){
        SecureZeroMemory(h.text.data(),h.text.size()*sizeof(wchar_t));
        return;
    }
    h.captureEpoch=epoch; // even truncated automatic captures retain their privacy epoch
    // Offer only the format. Do not render or read HTML during capture.
    const bool offer = !h.cut && h.captureEpoch && h.images.empty() && h.files.empty() &&
        linkpreview::EligibleClipboard(h.text) && HtmlFormat() && IsClipboardFormatAvailable(HtmlFormat());
    const auto address = offer ? h.text : std::wstring{};
    if (!Land(h)) return;
    QueueSourceIcon(sequence,h.sourceApp); // only accepted, non-private capture. No disk work on UI thread.
    if (offer && listening && sequence == GetClipboardSequenceNumber() && !items.empty() &&
        items.front().kind == ShelfKind::Link && items.front().text == address) {
        pageOffer = items.front().id;
        pageSequence = sequence;
    }
    if (notify) PostMessageW(notify, msg, 0, 0);
}

void Shelf::QueueSourceIcon(DWORD sequence,const std::wstring& source) {
    if(!listening||!sequence||GetClipboardSequenceNumber()!=sequence||source.empty()||shelfmeta::PrivateApp(source))return;
    std::wstring path;
    std::wstring package;
    const auto observed=ClipboardSource(&path,&package);
    const auto key=shelfmeta::Lower(shelfmeta::Source(source));
    if(key!=shelfmeta::Lower(shelfmeta::Source(observed))||GetClipboardSequenceNumber()!=sequence)return;
    const auto signature=package.empty()?shelfmeta::OwnerIconSignature(key,path):shelfmeta::PackageOwnerIconSignature(key,package);
    if(!signature||(package.empty()&&shelfio::Remote(path)))return;
    auto& cache=work->sourceIcons;
    auto found=cache.find(key);
    if(found!=cache.end()&&found->second.signature){
        // Two different observed executables with the same basename are
        // ambiguous: never continue showing a possibly false icon.
        if(found->second.signature!=signature){found->second.ambiguous=true;found->second.pixels.reset();}
        return;
    }
    if(found==cache.end()&&cache.size()>=kOwnerIconMax)return;
    {
        std::lock_guard<std::mutex> g(work->lock);
        if(work->iconJobs.size()>=16)return;
        work->iconJobs.push_back({key,std::move(path),signature,captureEpoch,std::move(package)});
    }
    if(found!=cache.end())found->second=Work::OwnerIcon{signature,false,{}};
    else cache.emplace(key,Work::OwnerIcon{signature,false,{}});
    Previews();
}

void Shelf::RequestCopiedPage(uint64_t id) {
    // Defer OLE until after drawing. A posted message alone cannot opt in.
    if (CanReadCopiedPage(id) && clipWnd && PostMessageW(clipWnd, kReadCopiedPage, 0, 0))
        pagePending = true;
}

void Shelf::ReadCopiedPage() {
    if (!pagePending) return;
    pagePending = false;
    const auto id = pageOffer;
    const DWORD sequence = pageSequence;
    auto current = [&] {
        return id && listening && opts.capture && id == pageOffer && sequence &&
               sequence == pageSequence && sequence == GetClipboardSequenceNumber() && Find(id);
    };
    if (!current()) return;
    const auto address = Find(id)->text;
    if (!linkpreview::EligibleClipboard(address)) return;
    ComPtr<IDataObject> data;
    std::string raw;
    linkpreview::Metadata page;
    if (SUCCEEDED(OleGetClipboard(&data)) && data && current() && !Private(data.Get()) &&
        current() && !shelfmeta::PrivateApp(ClipboardSource()) && current() &&
        Bytes(data.Get(), HtmlFormat(), -1, raw, linkpreview::MaxHead) && current()) {
        std::string ascii;
        for (wchar_t ch : address) ascii.push_back(static_cast<char>(ch));
        page = linkpreview::CopiedPage(raw, ascii);
    }
    data.Reset();
    if (!raw.empty()) SecureZeroMemory(raw.data(), raw.size());
    if (!current()) return;
    pageOffer = 0;
    auto wide = [](const std::string& text) {
        std::wstring result(text.size(), L'\0');
        if (!text.empty()) {
            const int size = static_cast<int>(text.size());
            const int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), size, result.data(), size);
            result.resize(static_cast<size_t>(n));
        }
        return result;
    };
    auto* card = Get(id);
    if (!card || card->text != address) return;
    auto title = wide(page.title), description = wide(page.description);
    if (!page || shelfmeta::LooksSensitive(title) || shelfmeta::LooksSensitive(description)) {
        news = L"No matching details in this copy";
    } else {
        card->copiedTitle = std::move(title);
        card->copiedDescription = std::move(description);
        ++version; // refresh the view without scheduling a save
    }
    if (notify) PostMessageW(notify, msg, 0, 0);
}

LRESULT CALLBACK Shelf::ClipProc(HWND hwnd, UINT m, WPARAM wp, LPARAM lp) {
    if (m == WM_NCCREATE) SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
    auto* self = reinterpret_cast<Shelf*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (!self) return DefWindowProcW(hwnd, m, wp, lp);
    if (m == kReadCopiedPage) {
        self->ReadCopiedPage();
        return 0;
    }
    if (m == WM_CLIPBOARDUPDATE) {
        self->OnClip();
        return 0;
    }
    if (m == WM_TIMER) {
        KillTimer(hwnd, wp); // all one-shot
        if (wp == shelfio::kClipTimer) self->ReadClip();
        else if (wp == shelfio::kSaveTimer && self->saveDue) self->Save();
        else if (wp == shelfio::kAgeTimer) self->Age(), self->ScheduleAge();
        else if (wp == shelfio::kUndoTimer) self->Expire();
        return 0;
    }
    if (m == WM_HOTKEY) { // ctrl+z, only while it's held
        self->AskUndo();
        return 0;
    }
    return DefWindowProcW(hwnd, m, wp, lp);
}

void Shelf::Window() {
    if (clipWnd) return;
    static bool registered = false;
    HINSTANCE inst = GetModuleHandleW(nullptr);
    if (!registered) {
        WNDCLASSW wc{};
        wc.lpfnWndProc = ClipProc;
        wc.hInstance = inst;
        wc.lpszClassName = kClass;
        registered = RegisterClassW(&wc) != 0;
    }
    clipWnd = CreateWindowExW(0, kClass, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, inst, this); // message-only: never seen, never focused
    if (!clipWnd) OutputDebugStringW(L"[shelf] no message window: saves are immediate, no clipboard capture\n");
}

}
