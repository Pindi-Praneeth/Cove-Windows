#include "verification.h"
#include "safe_file.h"
// The shelf on disk: one dpapi-encrypted file written atomically, images it keeps encrypted beside it, and the previews the worker makes.
#include "shelf_impl.h"
#include "shelf_provenance.h"
#include "shelf_serialize_escape.h"
#include "shelf_parse_spans.h"

#include <dpapi.h>
#include <objbase.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <shobjidl.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <algorithm>
#include <atomic>
#include <cstring>
#include <cwchar>
#include <thread>
#include <unordered_set>
#include <unordered_map>

#include "sys.h"

#pragma comment(lib, "crypt32.lib")

using Microsoft::WRL::ComPtr;

namespace sys {

namespace {

constexpr wchar_t kKeepVal[] = L"ShelfKeep";
constexpr wchar_t kDatName[] = L"\\shelf.dat", kOldName[] = L"\\shelf.txt"; // the old plain file is read once, then gone
constexpr wchar_t kImgExt[] = L".img";
constexpr wchar_t kTextName[] = L"%016llx-%016llx-%llx-%u-%08x.txt"; // its start's hash, all of its hash, its bytes, cut or not, when: enough to find its card again
constexpr wchar_t kTextScan[] = L"%16llx-%16llx-%llx-%u-%8x";
constexpr wchar_t kFilesDir[] = L"\\files", kOnward[] = L"+"; // a line that goes on with the card before it
constexpr char kSalt[] = "Cove shelf"; // fixed DPAPI context entropy, not a secret or a same-account security boundary
constexpr wchar_t kHeader[] = L"cove-shelf 2";
constexpr size_t kLineFiles = 10; // files under one line: an older version takes no more, and reads a long stack as several cards instead of losing the rest
constexpr size_t kTextFileMax = 2 * shelfio::kTextMax * sizeof(wchar_t); // encrypted, with room to spare
constexpr size_t kFileMax = 512u << 20, kOldMax = 1u << 20; // nothing longer is written either: it couldn't be read back
constexpr int kReadTries = 10;
constexpr DWORD kReadWaitMs = 50; // a backup or a virus scan has the file open: it's let go soon
constexpr UINT kStripRows = 64; // a picture is decoded this many rows at a time, straight into what's handed over
constexpr char kPngSign[] = "\x89PNG\r\n\x1A\n";
std::atomic<bool> noFile{false}; // not keeping any more: a save still being written leaves nothing behind
std::atomic<bool> asideDue{false}; // the saved shelf couldn't be read nor moved away: nothing is written over it
constexpr int64_t kUnixDiff = 11644473600LL; // seconds from 1601 to 1970

DATA_BLOB Salt() { return {(DWORD)(sizeof(kSalt) - 1), (BYTE*)kSalt}; }

using shelfparse::Lines;
using shelfparse::Unescape;

ComPtr<IWICImagingFactory> Wic() { // per call: the worker and the ui thread each make their own
    ComPtr<IWICImagingFactory> f;
    CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&f));
    return f;
}

ComPtr<IWICBitmapFrameDecode> Frame(IWICImagingFactory* wic, const std::string& bytes, ComPtr<IWICStream>& keep) {
    ComPtr<IWICBitmapDecoder> dec;
    ComPtr<IWICBitmapFrameDecode> fr;
    if (bytes.empty() || FAILED(wic->CreateStream(&keep)) || FAILED(keep->InitializeFromMemory((BYTE*)bytes.data(), (DWORD)bytes.size())) ||
        FAILED(wic->CreateDecoderFromStream(keep.Get(), nullptr, WICDecodeMetadataCacheOnDemand, &dec)) || FAILED(dec->GetFrame(0, &fr)))
        return nullptr;
    return fr;
}

ComPtr<IWICBitmapSource> Fit(IWICImagingFactory* wic, IWICBitmapSource* src, UINT maxPx, const GUID& fmt, UINT& w, UINT& h) { // no side over maxPx, 32 bits a pixel; nothing is decoded yet
    UINT sw = 0, sh = 0;
    if (FAILED(src->GetSize(&sw, &sh)) || !sw || !sh) return nullptr;
    double k = (std::min)(1.0, (double)maxPx / (std::max)(sw, sh)); // never upscaled
    w = (std::max)(1u, (UINT)(sw * k));
    h = (std::max)(1u, (UINT)(sh * k));
    ComPtr<IWICBitmapSource> cur = src;
    if (w != sw || h != sh) {
        ComPtr<IWICBitmapScaler> sc;
        if (FAILED(wic->CreateBitmapScaler(&sc)) || FAILED(sc->Initialize(src, w, h, WICBitmapInterpolationModeFant))) return nullptr;
        cur = sc;
    }
    ComPtr<IWICFormatConverter> cv;
    if (FAILED(wic->CreateFormatConverter(&cv)) || FAILED(cv->Initialize(cur.Get(), fmt, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom))) return nullptr;
    return cv;
}

bool Pixels32(IWICImagingFactory* wic, IWICBitmapSource* src, UINT maxPx, const GUID& fmt, UINT& w, UINT& h, std::vector<uint32_t>& px) {
    ComPtr<IWICBitmapSource> fit = Fit(wic, src, maxPx, fmt, w, h);
    if (!fit) return false;
    px.assign((size_t)w * h, 0);
    return SUCCEEDED(fit->CopyPixels(nullptr, w * 4, (UINT)(px.size() * 4), (BYTE*)px.data()));
}

ComPtr<IStream> EncodePng(IWICImagingFactory* wic, IWICBitmapSource* src) { // into memory
    ComPtr<IStream> out;
    ComPtr<IWICBitmapEncoder> enc;
    ComPtr<IWICBitmapFrameEncode> fe;
    if (FAILED(CreateStreamOnHGlobal(nullptr, TRUE, &out)) || FAILED(wic->CreateEncoder(GUID_ContainerFormatPng, nullptr, &enc)) ||
        FAILED(enc->Initialize(out.Get(), WICBitmapEncoderNoCache)) || FAILED(enc->CreateNewFrame(&fe, nullptr)) || FAILED(fe->Initialize(nullptr)) ||
        FAILED(fe->WriteSource(src, nullptr)) || FAILED(fe->Commit()) || FAILED(enc->Commit()))
        return nullptr;
    return out;
}

bool Streamed(IStream* from, std::string& out) { // what was written to it
    HGLOBAL mem = nullptr;
    STATSTG st{};
    if (FAILED(GetHGlobalFromStream(from, &mem)) || FAILED(from->Stat(&st, STATFLAG_NONAME))) return false;
    if (const void* p = GlobalLock(mem)) {
        out.assign((const char*)p, (size_t)st.cbSize.QuadPart);
        GlobalUnlock(mem);
    }
    return !out.empty();
}

HGLOBAL Block(const void* data, size_t n) {
    HGLOBAL mem = n ? GlobalAlloc(GMEM_MOVEABLE, n) : nullptr;
    if (!mem) return nullptr;
    if (void* p = GlobalLock(mem)) {
        memcpy(p, data, n);
        GlobalUnlock(mem);
        return mem;
    }
    GlobalFree(mem);
    return nullptr;
}

bool ReadOpen(HANDLE f, std::string& out, size_t max) { // the whole of an open file
    LARGE_INTEGER size{};
    if (!GetFileSizeEx(f, &size) || size.QuadPart <= 0 || (uint64_t)size.QuadPart > max || !SetFilePointerEx(f, {}, nullptr, FILE_BEGIN)) return false;
    out.resize((size_t)size.QuadPart);
    DWORD got = 0;
    return ReadFile(f, out.data(), (DWORD)out.size(), &got, nullptr) && got == out.size();
}

struct Opened { // a picture's first frame, from an open file or the shelf's own encrypted copy
    std::string bytes; // the decrypted one's: has to outlive the decoder, so it's first
    ComPtr<IWICImagingFactory> wic;
    ComPtr<IWICStream> stream;
    ComPtr<IWICBitmapFrameDecode> frame;

    Opened(HANDLE file, bool owned) {
        wic = Wic();
        if (!wic || file == INVALID_HANDLE_VALUE) return;
        if (owned) {
            if (shelfio::ReadImage(file, bytes)) frame = Frame(wic.Get(), bytes, stream);
            return;
        }
        ComPtr<IWICBitmapDecoder> dec;
        if (!SetFilePointerEx(file, {}, nullptr, FILE_BEGIN) || FAILED(wic->CreateDecoderFromFileHandle((ULONG_PTR)file, nullptr, WICDecodeMetadataCacheOnDemand, &dec))) return;
        if (FAILED(dec->GetFrame(0, &frame))) frame.Reset();
    }
    ~Opened() {
        frame.Reset();
        stream.Reset();
        SecureZeroMemory(bytes.data(), bytes.size());
    }
    Opened(const Opened&) = delete;
    Opened& operator=(const Opened&) = delete;
};

bool DibToPng(const std::string& dib, std::string& png) { // a clipboard bitmap made into a png
    if (dib.size() < sizeof(BITMAPINFOHEADER)) return false;
    const auto* bi = reinterpret_cast<const BITMAPINFOHEADER*>(dib.data());
    if (bi->biSize < sizeof(BITMAPINFOHEADER) || bi->biSize > dib.size()) return false;
    DWORD colors = bi->biClrUsed ? bi->biClrUsed : bi->biBitCount <= 8 ? 1u << bi->biBitCount : 0;
    DWORD masks = bi->biCompression == BI_BITFIELDS && bi->biSize == sizeof(BITMAPINFOHEADER) ? 12 : 0;
    BITMAPFILEHEADER fh{};
    fh.bfType = 0x4D42; // "BM": the bmp decoder reads every header kind and row order for us
    fh.bfSize = (DWORD)(sizeof(fh) + dib.size());
    fh.bfOffBits = (DWORD)(sizeof(fh) + bi->biSize + masks + colors * 4);
    std::string bmp((const char*)&fh, sizeof(fh));
    bmp += dib;
    ComPtr<IWICImagingFactory> wic = Wic();
    ComPtr<IWICStream> in;
    ComPtr<IWICBitmapFrameDecode> fr = wic ? Frame(wic.Get(), bmp, in) : nullptr;
    ComPtr<IStream> out = fr ? EncodePng(wic.Get(), fr.Get()) : nullptr;
    return out && Streamed(out.Get(), png);
}

bool ShellThumb(const std::wstring& path, UINT px, Shelf::Pixels& out) { // explorer's thumbnail, or the type's icon
    ComPtr<IShellItemImageFactory> f;
    if (FAILED(SHCreateItemFromParsingName(path.c_str(), nullptr, IID_PPV_ARGS(&f)))) return false; // moved or deleted since
    HBITMAP bmp = nullptr;
    DWORD attr = GetFileAttributesW(path.c_str());
    bool remote = shelfio::Remote(path) || (attr != INVALID_FILE_ATTRIBUTES && (attr & (FILE_ATTRIBUTE_OFFLINE | FILE_ATTRIBUTE_RECALL_ON_DATA_ACCESS)));
    SIIGBF flags = (SIIGBF)(SIIGBF_RESIZETOFIT | (remote ? SIIGBF_INCACHEONLY : 0)); // a share or a cloud placeholder: only what's cached, never a download
    if (FAILED(f->GetImage({(LONG)px, (LONG)px}, flags, &bmp)) || !bmp) return false;
    BITMAP bm{};
    GetObjectW(bmp, sizeof(bm), &bm);
    bool ok = bm.bmWidth > 0 && bm.bmHeight > 0 && shelfthumb::Within(static_cast<UINT>(bm.bmWidth),static_cast<UINT>(bm.bmHeight),px);
    if (ok) {
        out.w = (UINT)bm.bmWidth;
        out.h = (UINT)bm.bmHeight;
        out.px.assign((size_t)out.w * out.h, 0);
        BITMAPINFO bi{};
        bi.bmiHeader = {sizeof(BITMAPINFOHEADER), bm.bmWidth, -bm.bmHeight, 1, 32, BI_RGB}; // top-down
        HDC dc = GetDC(nullptr);
        ok = GetDIBits(dc, bmp, 0, out.h, out.px.data(), &bi, DIB_RGB_COLORS) == (int)out.h;
        ReleaseDC(nullptr, dc);
    }
    DeleteObject(bmp);
    if (!ok) return false;
    bool alpha = std::any_of(out.px.begin(), out.px.end(), [](uint32_t p) { return (p >> 24) != 0; });
    for (uint32_t& p : out.px) {
        if (!alpha) { // photos come back with no alpha at all: opaque
            p |= 0xFF000000u;
            continue;
        }
        uint32_t a = p >> 24, r = (std::min)((p >> 16) & 0xFF, a), g = (std::min)((p >> 8) & 0xFF, a), b = (std::min)(p & 0xFF, a); // a valid premultiplied pixel
        p = a << 24 | r << 16 | g << 8 | b;
    }
    out.icon = alpha && !shelfkind::IsImageName(path); // a document's or a folder's icon: it sits on frosted glass
    return true;
}

constexpr wchar_t kAsideExt[] = L".unreadable-", kAsides[] = L"shelf.dat.unreadable-*";

bool SetAside(const std::wstring& file) { // unreadable: kept for whoever wants it, never overwritten; false: still in its place
    SYSTEMTIME t;
    GetLocalTime(&t);
    wchar_t stamp[48];
    swprintf_s(stamp, L"%s%04u%02u%02u-%02u%02u%02u", kAsideExt, t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
    safefile::Parents parents;
    if (!parents.Pin(file)) return false;
    auto h = safefile::Open(file, false, DELETE);
    const bool ok = h ? safefile::Rename(h.get(), file + stamp) : GetLastError() == ERROR_FILE_NOT_FOUND;
    OutputDebugStringW(ok ? L"[shelf] saved shelf unreadable, set aside\n" : L"[shelf] saved shelf unreadable and in use\n");
    return ok;
}

bool HasAside(const std::wstring& dir) { // one is waiting: what's in the shelf's folders may be its
    WIN32_FIND_DATAW fd;
    HANDLE f = FindFirstFileW((dir + L"\\" + kAsides).c_str(), &fd);
    if (f == INVALID_HANDLE_VALUE) return GetLastError() != ERROR_FILE_NOT_FOUND;
    FindClose(f);
    return true;
}

bool Newer(const std::wstring& a, const std::wstring& b) { // a was written after b; false when either isn't there
    WIN32_FILE_ATTRIBUTE_DATA x{}, y{};
    return GetFileAttributesExW(a.c_str(), GetFileExInfoStandard, &x) && GetFileAttributesExW(b.c_str(), GetFileExInfoStandard, &y) && CompareFileTime(&x.ftLastWriteTime, &y.ftLastWriteTime) > 0;
}

bool HexName(const std::wstring& s, size_t count) {
    return s.size() == count && s.find_first_not_of(L"0123456789abcdef") == std::wstring::npos;
}

bool DropName(const std::wstring& name) {
    constexpr wchar_t shape[] = L"Dropped 0000-00-00 000000";
    const size_t n = std::size(shape) - 1;
    if (name.size() < n) return false;
    for (size_t i = 0; i < n; ++i)
        if (shape[i] == L'0' ? (name[i] < L'0' || name[i] > L'9') : name[i] != shape[i]) return false;
    return name.size() == n || (name.size() > n + 1 && name[n] == L' ' && name.find_first_not_of(L"0123456789", n + 1) == std::wstring::npos);
}

bool BlobName(const std::wstring& leaf);

void DeleteAll(const std::wstring& dir, const wchar_t* pattern) {
    safefile::Parents pin;
    if (!pin.Pin(dir, true)) return;
    WIN32_FIND_DATAW fd{};
    HANDLE f = FindFirstFileW((dir + L"\\" + pattern).c_str(), &fd);
    if (f == INVALID_HANDLE_VALUE) return;
    do {
        if (fd.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) continue;
        if (dir == shelfio::ImageDir() && !BlobName(fd.cFileName)) continue;
        safefile::Remove(dir + L"\\" + fd.cFileName);
    } while (FindNextFileW(f, &fd));
    FindClose(f);
}

std::unordered_set<std::wstring> Names(const std::wstring& dir) { // the files in a folder
    std::unordered_set<std::wstring> out;
    WIN32_FIND_DATAW fd{};
    HANDLE f = dir.empty() ? INVALID_HANDLE_VALUE : FindFirstFileExW((dir + L"\\*").c_str(), FindExInfoBasic, &fd, FindExSearchNameMatch, nullptr, FIND_FIRST_EX_LARGE_FETCH);
    if (f == INVALID_HANDLE_VALUE) return out;
    do {
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) out.insert(fd.cFileName);
    } while (FindNextFileW(f, &fd));
    FindClose(f);
    return out;
}

void WipeDirs(const std::wstring& t) {
    safefile::Parents pin;
    if (!pin.Pin(t, true)) return;
    WIN32_FIND_DATAW fd{};
    HANDLE f = FindFirstFileW((t + L"\\*").c_str(), &fd);
    if (f == INVALID_HANDLE_VALUE) return;
    do {
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) continue;
        if (t == shelfio::FilesDir() ? !DropName(fd.cFileName) : !HexName(fd.cFileName, 16)) continue;
        std::wstring sub = t + L"\\" + fd.cFileName;
        DeleteAll(sub, L"*");
        safefile::Remove(sub, true);
    } while (FindNextFileW(f, &fd));
    FindClose(f);
}

void WipeTemp() { WipeDirs(shelfio::TempDir()); } // owned images made real for a drag or a paste, from the last run

struct TextFile { // what a long text's file name says
    unsigned long long head = 0, hash = 0, bytes = 0;
    unsigned cut = 0, when = 0;
};

bool ReadName(const std::wstring& leaf, TextFile& t) {
    if (leaf.find_first_of(L"\\/:") != std::wstring::npos) return false; // a name in the shelf's own folder and nothing else
    if (swscanf_s(leaf.c_str(), kTextScan, &t.head, &t.hash, &t.bytes, &t.cut, &t.when) != 5 || t.cut > 1) return false;
    wchar_t expected[96];
    swprintf_s(expected, kTextName, t.head, t.hash, t.bytes, t.cut, t.when);
    return leaf == expected;
}

bool BlobName(const std::wstring& leaf) {
    TextFile t;
    return (leaf.ends_with(kImgExt) && HexName(leaf.substr(0, leaf.size() - 4), 24)) || ReadName(leaf, t);
}

void Attach(ShelfItem& it, const std::wstring& leaf) {
    TextFile t;
    if (!ReadName(leaf, t)) return;
    it.textBlob = shelfio::ImageDir() + L"\\" + leaf;
    it.textBytes = t.bytes;
    it.textHash = t.hash;
    it.textCut = t.cut != 0;
}

size_t HeadLen(const std::wstring& s) { // never half a surrogate pair
    size_t n = (std::min)(s.size(), shelfio::kTextHead);
    return n && n < s.size() && IS_HIGH_SURROGATE(s[n - 1]) ? n - 1 : n;
}

void Reunite(std::vector<ShelfItem>& items) { // an older version keeps only a long text's start: its file is still here, by that start's hash
    auto lone = [](const ShelfItem& it) { return !it.HasFiles() && !it.Long() && (it.text.size() == shelfio::kTextHead || it.text.size() + 1 == shelfio::kTextHead); };
    if (std::none_of(items.begin(), items.end(), lone)) return;
    std::unordered_set<std::wstring> taken;
    for (const auto& it : items)
        if (it.Long()) taken.insert(it.textBlob);
    std::wstring dir = shelfio::ImageDir();
    struct Loose {
        unsigned long long head;
        std::wstring leaf;
        FILETIME at;
    };
    std::vector<Loose> loose; // two texts may start the same: a file for each
    WIN32_FIND_DATAW fd;
    HANDLE f = FindFirstFileW((dir + L"\\*.txt").c_str(), &fd);
    if (f == INVALID_HANDLE_VALUE) return;
    do {
        TextFile t;
        if (ReadName(fd.cFileName, t) && !taken.count(dir + L"\\" + fd.cFileName)) loose.push_back({t.head, fd.cFileName, fd.ftLastWriteTime});
    } while (FindNextFileW(f, &fd));
    FindClose(f);
    std::sort(loose.begin(), loose.end(), [](const Loose& a, const Loose& b) { return CompareFileTime(&a.at, &b.at) > 0; }); // newest first, as the cards are
    for (auto& it : items) {
        if (!lone(it)) continue;
        const unsigned long long head = shelfio::Hash(it.text.data(), it.text.size() * sizeof(wchar_t));
        auto at = std::find_if(loose.begin(), loose.end(), [head](const Loose& l) { return l.head == head; });
        if (at == loose.end()) continue;
        Attach(it, at->leaf);
        loose.erase(at); // a file belongs to one card
    }
}

}

namespace shelfio {

std::wstring Dir() {
    if (verification::Active()) return verification::root;
    PWSTR base = nullptr;
    std::wstring path;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &base))) path = std::wstring(base) + L"\\CovePreview";
    CoTaskMemFree(base);
    return path;
}

std::wstring ImageDir() {
    std::wstring d = Dir();
    return d.empty() ? d : d + L"\\shelf";
}

std::wstring FilesDir() {
    static const std::wstring dir = ImageDir().empty() ? L"" : ImageDir() + kFilesDir; // asked for every file of a card: found once
    return dir;
}

bool Held(const std::wstring& path) {
    std::wstring d = FilesDir();
    if (d.empty() || !path.starts_with(d + L"\\")) return false;
    const auto at = path.find(L'\\', d.size() + 1);
    return at != std::wstring::npos && DropName(path.substr(d.size() + 1, at - d.size() - 1)) &&
           safefile::Component(path.substr(at + 1));
}

// A persisted flag or an external file drop never grants deletion authority.
// Keep the identity of each file this process actually created.
static std::mutex createdLock;
static std::unordered_map<std::wstring, FILE_ID_INFO> created;

void Remember(const std::wstring& path) {
    safefile::Parents parents;
    if (!parents.Pin(path)) return;
    auto h = safefile::Open(path, false, 0);
    FILE_ID_INFO id{};
    if (!h || !GetFileInformationByHandleEx(h.get(), FileIdInfo, &id, sizeof(id))) return;
    std::lock_guard lock(createdLock);
    created[path] = id;
}

void DiscardCreated(const std::wstring& path) {
    const auto images = ImageDir();
    const bool held = Held(path);
    if (images.empty() || (!held && (!path.starts_with(images + L"\\") || !BlobName(path.substr(images.size() + 1))))) return;
    safefile::Parents parents;
    if (!parents.Pin(path)) return;
    auto h = safefile::Open(path, false, DELETE);
    FILE_ID_INFO id{};
    if (!h || !GetFileInformationByHandleEx(h.get(), FileIdInfo, &id, sizeof(id))) return;
    std::lock_guard lock(createdLock);
    auto found = created.find(path);
    if (found == created.end() || memcmp(&found->second, &id, sizeof(id)) || !safefile::Dispose(h.get())) return;
    created.erase(found);
    h.reset();
    parents.locks.clear();
    if (held) safefile::Remove(path.substr(0, path.find_last_of(L'\\')), true);
}

std::wstring TempDir() {
    if (verification::Active()) return verification::root + L"\\scratch";
    wchar_t buf[MAX_PATH + 1];
    DWORD n = GetTempPathW(MAX_PATH + 1, buf);
    return n && n <= MAX_PATH ? std::wstring(buf, n) + L"CovePreview Shelf" : L"";
}

std::string Utf8(const std::wstring& s) {
    int n = WideCharToMultiByte(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0, nullptr, nullptr);
    std::string out(n > 0 ? n : 0, '\0');
    if (n > 0) WideCharToMultiByte(CP_UTF8, 0, s.data(), (int)s.size(), out.data(), n, nullptr, nullptr);
    return out;
}

std::wstring Wide(const std::string& s) {
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    std::wstring out(n > 0 ? n : 0, L'\0');
    if (n > 0) MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), out.data(), n);
    return out;
}

bool Protect(const std::string& plain, std::string& blob) {
    DATA_BLOB in = {(DWORD)plain.size(), (BYTE*)plain.data()}, salt = Salt(), out{};
    if (!CryptProtectData(&in, L"Cove shelf", &salt, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out)) return false; // user-scoped Windows DPAPI protection for saved history
    blob.assign((const char*)out.pbData, out.cbData);
    LocalFree(out.pbData);
    return true;
}

bool Unprotect(const std::string& blob, std::string& plain) {
    DATA_BLOB in = {(DWORD)blob.size(), (BYTE*)blob.data()}, salt = Salt(), out{};
    if (blob.empty() || !CryptUnprotectData(&in, nullptr, &salt, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out)) return false; // another user's, or damaged
    plain.assign((const char*)out.pbData, out.cbData);
    SecureZeroMemory(out.pbData, out.cbData);
    LocalFree(out.pbData);
    return true;
}

bool ReadAll(const std::wstring& path, std::string& out, size_t max) {
    HANDLE f = OpenShared(path);
    if (f == INVALID_HANDLE_VALUE) return false;
    bool ok = ReadOpen(f, out, max);
    CloseHandle(f);
    return ok;
}

HANDLE OpenShared(const std::wstring& path) {
    return CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
}

bool WriteAtomic(const std::wstring& path, const std::string& bytes) {
    SHCreateDirectoryExW(nullptr, path.substr(0, path.find_last_of(L'\\')).c_str(), nullptr);
    return safefile::Write(path, bytes, true);
}

bool StoreNew(const std::wstring& path, const std::string& blob) {
    if (ImageDir().empty()) return false;
    SHCreateDirectoryExW(nullptr, ImageDir().c_str(), nullptr);
    if (!safefile::Write(path, blob)) return false;
    Remember(path);
    return true;
}

int64_t Now() {
    FILETIME ft;
    GetSystemTimeAsFileTime(&ft);
    return (int64_t)(((uint64_t)ft.dwHighDateTime << 32 | ft.dwLowDateTime) / 10000000ULL) - kUnixDiff;
}

uint64_t Hash(const void* data, size_t n) { // fnv-1a 64
    uint64_t h = 1469598103934665603ULL;
    const auto* p = static_cast<const uint8_t*>(data);
    for (size_t i = 0; i < n; ++i) h = (h ^ p[i]) * 1099511628211ULL;
    return h;
}

bool StoreImage(Shelf::Work::Img& img, ShelfFile& out) {
    std::string png;
    if (img.dib) {
        if (!DibToPng(img.bytes, png)) return false;
        img.bytes.swap(png);
    }
    if (img.bytes.empty() || img.bytes.size() > kImageMax) return false;
    if(img.verifyRaster){
        if(!shelfmeta::BoundedRaster(img.bytes,false))return false;
        auto wic=Wic();ComPtr<IWICStream> stream;
        auto frame=wic?Frame(wic.Get(),img.bytes,stream):nullptr;
        UINT w=0,h=0;
        if(!frame||FAILED(frame->GetSize(&w,&h))||!shelfmeta::RasterSize(w,h))return false;
        UINT tw=0,th=0;
        auto thumb=Fit(wic.Get(),frame.Get(),64,GUID_WICPixelFormat32bppPBGRA,tw,th);
        if(!thumb||!tw||!th)return false;
        std::vector<uint32_t> px(size_t(tw)*th);
        if(FAILED(thumb->CopyPixels(nullptr,tw*4,static_cast<UINT>(px.size()*4),reinterpret_cast<BYTE*>(px.data()))))return false;
    }
    std::string blob;
    if (!Protect(img.bytes, blob)) return false;
    out.hash = Hash(img.bytes.data(), img.bytes.size());
    wchar_t leaf[48];
    swprintf_s(leaf, L"\\%016llx%08x%s", (unsigned long long)out.hash, (unsigned)GetTickCount(), kImgExt);
    out.path = ImageDir() + leaf;
    out.name = img.name;
    out.owned = true;
    out.sizeKnown=true;out.sizeBytes=img.bytes.size();
    SecureZeroMemory(img.bytes.data(), img.bytes.size());
    return StoreNew(out.path, blob);
}

bool LoadImage(const std::wstring& path, std::string& bytes) {
    std::string blob;
    return ReadAll(path, blob, kImageMax * 2) && Unprotect(blob, bytes);
}

bool ReadImage(HANDLE file, std::string& bytes) {
    std::string blob;
    return ReadOpen(file, blob, kImageMax * 2) && Unprotect(blob, bytes);
}

bool StoreText(const std::wstring& text, ShelfItem& out) {
    size_t head = HeadLen(text), bytes = text.size() * sizeof(wchar_t); // as it is, utf-16: what's pasted is what was copied, to the byte
    std::string plain((const char*)text.data(), bytes), blob;
    bool ok = Protect(plain, blob);
    SecureZeroMemory(plain.data(), plain.size());
    std::wstring dir = ImageDir();
    if (!ok || dir.empty()) return false;
    uint64_t hash = Hash(text.data(), bytes);
    wchar_t leaf[96];
    swprintf_s(leaf, kTextName, (unsigned long long)Hash(text.data(), head * sizeof(wchar_t)), (unsigned long long)hash, (unsigned long long)bytes, out.textCut ? 1u : 0u,
               (unsigned)GetTickCount());
    std::wstring path = dir + L"\\" + leaf;
    if (!StoreNew(path, blob)) return false;
    out.text = text.substr(0, head);
    out.textBlob = path;
    out.textBytes = bytes;
    out.textHash = hash;
    return true;
}

bool LoadText(const std::wstring& path, std::wstring& text) {
    std::string blob, plain;
    if (!ReadAll(path, blob, kTextFileMax) || !Unprotect(blob, plain)) return false;
    text.resize(plain.size() / sizeof(wchar_t));
    memcpy(text.data(), plain.data(), text.size() * sizeof(wchar_t));
    SecureZeroMemory(plain.data(), plain.size());
    return !text.empty();
}

bool Preview(const std::wstring& path, bool owned, UINT px, Shelf::Pixels& out) {
    if (!owned) {
        // Prefer a fresh bounded decode for actual local resident image files.
        // Do not hydrate placeholders/reparse points or bypass network cache rules.
        if(shelfkind::IsImageName(path)&&!shelfio::Remote(path)){
            const DWORD attrs=GetFileAttributesW(path.c_str());
            if(attrs!=INVALID_FILE_ATTRIBUTES&&!(attrs&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_OFFLINE|FILE_ATTRIBUTE_RECALL_ON_DATA_ACCESS))){
                HANDLE file=CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
                if(file!=INVALID_HANDLE_VALUE){
                    LARGE_INTEGER size{};
                    FILE_ATTRIBUTE_TAG_INFO tag{};
                    FILE_REMOTE_PROTOCOL_INFO remote{};
                    bool ok=false;
                    const bool resident=GetFileInformationByHandleEx(file,FileAttributeTagInfo,&tag,sizeof(tag))&&
                        !(tag.FileAttributes&(FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_OFFLINE|FILE_ATTRIBUTE_RECALL_ON_DATA_ACCESS));
                    const bool remoteHandle=GetFileInformationByHandleEx(file,FileRemoteProtocolInfo,&remote,sizeof(remote))!=FALSE;
                    if(resident&&!remoteHandle&&GetFileSizeEx(file,&size)&&size.QuadPart>0&&static_cast<uint64_t>(size.QuadPart)<=kImageMax){
                        Opened o(file,false);
                        if(o.frame&&SUCCEEDED(o.frame->GetSize(&out.sourceW,&out.sourceH))&&
                           shelfmeta::RasterSize(out.sourceW,out.sourceH))
                            ok=Pixels32(o.wic.Get(),o.frame.Get(),px,GUID_WICPixelFormat32bppPBGRA,out.w,out.h,out.px);
                    }
                    CloseHandle(file);
                    if(ok)return true;
                    out={}; // no claim about dimensions on the cached shell fallback
                }
            }
        }
        return ShellThumb(path,px,out);
    }
    std::string bytes;
    ComPtr<IWICImagingFactory> wic = Wic();
    ComPtr<IWICStream> keepStream;
    if (!wic || !LoadImage(path, bytes)) return false;
    ComPtr<IWICBitmapFrameDecode> fr = Frame(wic.Get(), bytes, keepStream);
    bool ok = fr && SUCCEEDED(fr->GetSize(&out.sourceW,&out.sourceH)) && Pixels32(wic.Get(), fr.Get(), px, GUID_WICPixelFormat32bppPBGRA, out.w, out.h, out.px);
    SecureZeroMemory(bytes.data(), bytes.size());
    return ok;
}

uint64_t PicSize(HANDLE file, bool owned) {
    Opened o(file, owned);
    UINT w = 0, h = 0;
    return o.frame && SUCCEEDED(o.frame->GetSize(&w, &h)) ? (uint64_t)w * h : 0;
}

HGLOBAL PicDib(HANDLE file, bool owned, UINT maxPx) {
    Opened o(file, owned);
    UINT w = 0, h = 0;
    ComPtr<IWICBitmapSource> src = o.frame ? Fit(o.wic.Get(), o.frame.Get(), maxPx, GUID_WICPixelFormat32bppBGRA, w, h) : nullptr;
    if (!src) return nullptr;
    const size_t stride = (size_t)w * 4;
    std::vector<BYTE> strip(stride * (std::min)(h, kStripRows));
    HGLOBAL mem = GlobalAlloc(GMEM_MOVEABLE, sizeof(BITMAPINFOHEADER) + stride * h); // the one copy of the pixels there is: filled in place
    BYTE* p = mem ? (BYTE*)GlobalLock(mem) : nullptr;
    bool ok = p != nullptr;
    if (ok) {
        BITMAPINFOHEADER bi = {sizeof(BITMAPINFOHEADER), (LONG)w, (LONG)h, 1, 32, BI_RGB}; // bottom-up: what most apps expect from a paste
        bi.biSizeImage = (DWORD)(stride * h);
        memcpy(p, &bi, sizeof(bi));
        p += sizeof(bi);
        for (UINT y = 0; ok && y < h; y += kStripRows) {
            UINT rows = (std::min)(kStripRows, h - y);
            WICRect part = {0, (INT)y, (INT)w, (INT)rows};
            ok = SUCCEEDED(src->CopyPixels(&part, (UINT)stride, (UINT)(stride * rows), strip.data()));
            for (UINT i = 0; ok && i < rows; ++i) memcpy(p + stride * (h - 1 - y - i), strip.data() + stride * i, stride);
        }
        GlobalUnlock(mem);
    }
    if (ok) return mem;
    if (mem) GlobalFree(mem);
    return nullptr;
}

HGLOBAL PicPng(HANDLE file, bool owned, UINT maxPx) {
    char head[sizeof(kPngSign) - 1] = {}; // read first: the decoder has the file's place after that
    DWORD got = 0;
    bool png = !owned && SetFilePointerEx(file, {}, nullptr, FILE_BEGIN) && ReadFile(file, head, sizeof(head), &got, nullptr) && got == sizeof(head) && memcmp(head, kPngSign, sizeof(head)) == 0;
    Opened o(file, owned);
    UINT w = 0, h = 0;
    if (!o.frame || FAILED(o.frame->GetSize(&w, &h))) return nullptr;
    std::string raw;
    if ((std::max)(w, h) <= maxPx) { // a png that's small enough goes as it is: nothing to decode
        const std::string& bytes = owned ? o.bytes : raw;
        if (png && !ReadOpen(file, raw, kImageMax)) raw.clear(); // too long to be handed over whole: made smaller below
        if (bytes.size() > sizeof(kPngSign) && memcmp(bytes.data(), kPngSign, sizeof(kPngSign) - 1) == 0) return Block(bytes.data(), bytes.size());
    }
    ComPtr<IWICBitmapSource> src = Fit(o.wic.Get(), o.frame.Get(), maxPx, GUID_WICPixelFormat32bppBGRA, w, h);
    ComPtr<IStream> out = src ? EncodePng(o.wic.Get(), src.Get()) : nullptr;
    return out && Streamed(out.Get(), raw) ? Block(raw.data(), raw.size()) : nullptr;
}

std::wstring Serialize(const std::vector<ShelfItem>& items, const std::vector<ShelfCollection>& collections) {
    using shelfserialize::AppendEscaped;
    std::wstring body = std::wstring(kHeader) + L"\n";
    wchar_t num[64];
    for (const auto& it : items) {
        swprintf_s(num, L"%d\t%s\t%d\t%lld\t%06X\t", (int)it.kind, it.pinned ? L"p" : L"-", it.count, (long long)it.at, it.rgb & 0xFFFFFF);
        const size_t leadStart = body.size();
        body += L"I\t";
        body += num;
        AppendEscaped(body, it.note);
        body += L'\t';
        // Only large file stacks need to repeat the record prefix.
        const std::wstring lead = it.files.size() > kLineFiles ? body.substr(leadStart) : std::wstring{};
        AppendEscaped(body, it.text);
        if (it.Long()) {
            body += L'\t';
            body.append(it.textBlob, it.textBlob.find_last_of(L'\\') + 1, std::wstring::npos);
        } else if (it.collection || !it.sourceApp.empty() || it.captured) body += L'\t';
        if (it.collection || !it.sourceApp.empty() || it.captured) {
            body += L"\tM\t";
            body += std::to_wstring(it.collection);
            body += L'\t';
            AppendEscaped(body, it.sourceApp);
        }
        if (it.captured) body += L"\tH";
        body += L'\n';
        for (size_t i = 0; i < it.files.size(); ++i) {
            const ShelfFile& f = it.files[i];
            if (i && i % kLineFiles == 0) {
                body += lead;
                body += L"\t\t";
                body += kOnward;
                body += L'\n';
            }
            swprintf_s(num, L"%s%s\t%016llX\t", f.dir ? L"d" : L"", f.owned ? L"o" : f.dir ? L"" : L"-", (unsigned long long)f.hash);
            body += L"F\t";
            body += num;
            AppendEscaped(body, f.name);
            body += L'\t';
            AppendEscaped(body, f.path);
            body += L'\n';
        }
    }
    for (const auto& collection : collections) {
        body += L"C\t";
        body += std::to_wstring(collection.id);
        body += L'\t';
        body += collection.pinned ? L'1' : L'0';
        body += L'\t';
        AppendEscaped(body, collection.name);
        body += L'\n';
    }
    return body;
}

bool Parse(const std::wstring& body, std::vector<ShelfItem>& out, std::vector<ShelfCollection>* collections) {
    // A future version such as 20 must never be loaded and rewritten as v2.
    auto end=body.find(L'\n');
    if (end==std::wstring::npos) end=body.size();
    if (end && body[end-1]==L'\r') --end;
    if (body.compare(0,end,kHeader)!=0) return false;
    bool first = true;
    Lines(body, [&](const std::wstring_view line) {
        if (first) {
            first = false;
            return;
        }
        const auto f = shelfparse::Split(line);
        if (f[0] == L"I" && f.size() >= 10 && f[9] == kOnward && !out.empty() && out.back().HasFiles()) return; // its files go on
        if (f[0] == L"I" && f.size() >= 8) {
            ShelfItem it;
            int kind = _wtoi(std::wstring(f[1]).c_str());
            it.kind = kind >= 0 && kind < (int)ShelfKind::kCount ? (ShelfKind)kind : ShelfKind::Text;
            it.pinned = f[2] == L"p";
            it.count = (std::max)(1, _wtoi(std::wstring(f[3]).c_str()));
            it.at = _wtoi64(std::wstring(f[4]).c_str());
            it.rgb = (uint32_t)wcstoul(std::wstring(f[5]).c_str(), nullptr, 16) & 0xFFFFFF;
            it.note = Unescape(f[6]).substr(0, Shelf::kNoteMax);
            it.text = Unescape(f[7]);
            if (f.size() >= 9 && !f[8].empty()) Attach(it, std::wstring(f[8]));
            if(f.size()>=12&&f[9]==L"M"){
                it.collection=shelfmeta::CollectionId(f[10]);
                it.sourceApp=shelfmeta::Source(Unescape(f[11]));
                it.captured=f.size()>=13&&f[12]==L"H";
            }
            out.push_back(std::move(it));
        } else if(f[0]==L"C"&&f.size()>=4&&collections&&collections->size()<shelfmeta::kCollectionsMax){
            const auto id=shelfmeta::CollectionId(f[1]);
            auto name=shelfmeta::Clean(Unescape(f[3]),shelfmeta::kCollectionNameMax);
            if(id && shelfmeta::ValidName(*collections,name)&&
                std::none_of(collections->begin(),collections->end(),[&](const auto& c){return c.id==id;}))
                collections->push_back({id,std::move(name),f[2]==L"1"});
        } else if (f[0] == L"F" && f.size() >= 5 && !out.empty() && out.back().files.size() < Shelf::kStackMax) {
            ShelfFile sf;
            sf.dir = f[1].find(L'd') != std::wstring::npos;
            sf.owned = f[1].find(L'o') != std::wstring::npos;
            sf.hash = wcstoull(std::wstring(f[2]).c_str(), nullptr, 16);
            sf.name = Unescape(f[3]);
            sf.path = Unescape(f[4]);
            if (sf.owned) {
                const auto images = ImageDir();
                wchar_t prefix[24];
                swprintf_s(prefix, L"\\%016llx", (unsigned long long)sf.hash);
                if (images.empty() || !sf.path.starts_with(images + prefix) || !sf.path.ends_with(kImgExt) ||
                    !BlobName(sf.path.substr(images.size() + 1))) return;
            }
            if (!sf.path.empty()) out.back().files.push_back(std::move(sf));
        }
    });
    return true;
}

void ParseOld(const std::wstring& body, std::vector<ShelfItem>& out) {
    Lines(body, [&](const std::wstring_view line) {
        if (line.size() < 3 || line[1] != L'\t') return;
        ShelfItem it;
        if (line[0] == L'F') {
            ShelfFile sf;
            sf.path.assign(line.substr(2));
            sf.name = PathFindFileNameW(sf.path.c_str());
            it.files.push_back(std::move(sf));
        } else if (line[0] == L'T') {
            it.text = Unescape(line.substr(2));
        } else {
            return;
        }
        out.push_back(std::move(it)); // the file is newest first already
    });
}

}

void shelfio::Write(Shelf::Work& w) {
    static bool oldDue = false, told = false; // one writer at a time: the plain file still to go, and that a save failed
    for (;;) {
        std::unique_ptr<Shelf::Work::Draft> d;
        {
            std::lock_guard<std::mutex> g(w.lock);
            d = std::move(w.draft);
            if (!d) { // nothing newer came meanwhile: the thread is gone
                w.writing = false;
                w.wrote.notify_all();
                return;
            }
        }
        std::wstring dir = Dir(), text = Serialize(d->items,d->collections);
        oldDue = oldDue || d->dropOld; // until a save succeeds
        d.reset();
        std::string body = Utf8(text), blob;
        SecureZeroMemory(text.data(), text.size() * sizeof(wchar_t));
        std::wstring().swap(text);
        bool ok = !dir.empty() && !body.empty() && body.size() < kFileMax && Protect(body, blob) && blob.size() <= kFileMax;
        SecureZeroMemory(body.data(), body.size());
        std::string().swap(body);
        if (asideDue && !noFile && SetAside(dir + kDatName)) asideDue = false;
        ok = ok && !noFile && !asideDue && WriteAtomic(dir + kDatName, blob);
        if (noFile) {
            if (!dir.empty()) safefile::Remove(dir + kDatName); // switched off while this was on its way
        } else if (!ok) {
            OutputDebugStringW(L"[shelf] save failed\n");
            std::lock_guard<std::mutex> g(w.lock);
            if (!told) { // said once; it also makes the shelf try once more
                Shelf::Work::Stored s;
                s.news = L"The shelf couldn't be saved";
                w.stored.push_back(std::move(s));
                if (w.notify) PostMessageW(w.notify, w.msg, 0, 0);
            }
            told = true;
        } else {
            told = false;
            if (oldDue) oldDue = !safefile::Remove(dir + kOldName) && GetLastError() != ERROR_FILE_NOT_FOUND; // its plain text is now only in the encrypted file
        }
    }
}

void Shelf::Save(bool dropOld) {
    saveDue = false;
    if (!turn || !keep) return; // off: nothing of the shelf reaches the disk but the images it holds, encrypted, wiped at the next launch
    auto d = std::make_unique<Work::Draft>();
    d->collections = collections;
    d->items = items; // short strings, a long text's start only: a copy costs the ui thread next to nothing
    d->dropOld = dropOld;
    std::shared_ptr<Work> w = work;
    {
        std::lock_guard<std::mutex> g(w->lock);
        if (w->draft) d->dropOld = d->dropOld || w->draft->dropOld;
        w->draft.swap(d); // an older one still waiting isn't worth writing any more
        if (w->writing) return;
        w->writing = true;
    }
    try {
        std::thread([w] { shelfio::Write(*w); }).detach();
    } catch (...) {
        shelfio::Write(*w); // no thread to be had: late, but saved
    }
}

void Shelf::Load() {
    std::wstring dir = shelfio::Dir();
    if (dir.empty()) return;
    std::string blob, plain;
    std::vector<ShelfItem> got;
    bool migrated = false;
    const std::wstring dat = dir + kDatName;
    const bool exists = GetFileAttributesW(dat.c_str()) != INVALID_FILE_ATTRIBUTES;
    bool whole = shelfio::ReadAll(dat, blob, kFileMax);
    for (int i = 0; exists && !whole && i < kReadTries; ++i) {
        Sleep(kReadWaitMs);
        whole = shelfio::ReadAll(dat, blob, kFileMax);
    }
    if (!exists && !whole && GetLastError() != ERROR_FILE_NOT_FOUND && GetLastError() != ERROR_PATH_NOT_FOUND) {
        keep = false;
        news = L"Saved shelf unavailable. Storage paused";
        return;
    }
    if (exists || whole) {
        bool valid = false;
        if (whole && shelfio::Unprotect(blob, plain)) {
            std::string().swap(blob); // ciphertext no longer needed; don't hold it while parsing
            {
                auto decoded = shelfio::Wide(plain);
                valid = shelfio::Parse(decoded, got, &collections);
                SecureZeroMemory(decoded.data(), decoded.size() * sizeof(wchar_t));
            } // decoded buffer and field views are gone before canonical validation
            if (valid) {
                auto canonical = shelfio::Serialize(got, collections);
                auto bytes = shelfio::Utf8(canonical);
                valid = bytes == plain; // identical strict byte-roundtrip rule
                SecureZeroMemory(canonical.data(), canonical.size() * sizeof(wchar_t));
                SecureZeroMemory(bytes.data(), bytes.size());
            }
        }
        if (!valid) { // its images stay too: they may be what someone wants back
            SecureZeroMemory(plain.data(), plain.size());
            collections.clear();
            asideDue = !SetAside(dat);
            news = L"The saved shelf couldn't be read. It was set aside, not deleted";
            return;
        }
    }
    if (whole) {
        SecureZeroMemory(plain.data(), plain.size());
        std::string().swap(plain);
        if (Newer(dat, dir + kOldName)) safefile::Remove(dir + kOldName); // moved over, but the app ended before its plain text went
    } else if (shelfio::ReadAll(dir + kOldName, blob, kOldMax)) {
        shelfio::ParseOld(shelfio::Wide(blob), got); // the plain shelf of before, moved over once
        migrated = true;
    }
    Reunite(got);
    const std::wstring images = shelfio::ImageDir() + L"\\";
    const std::unordered_set<std::wstring> held = Names(shelfio::ImageDir()); // one look at the folder, not one for every card
    auto there = [&](const std::wstring& path) { // the shelf's own files only: they're on this disk
        return (path.compare(0, images.size(), images) == 0 && held.count(path.substr(images.size()))) || GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES;
    };
    int64_t now = shelfio::Now();
    for (auto& it : got) {
        std::vector<ShelfFile> files;
        for (auto& f : it.files) {
            if ((f.owned || shelfio::Held(f.path)) && !there(f.path)) continue; // the shelf's own, and gone: dropped quietly. anyone else's stays, the page finds out where it is
            f.dir = f.dir && !f.owned;
            if (f.name.empty()) f.name = PathFindFileNameW(f.path.c_str());
            files.push_back(std::move(f));
        }
        bool hadFiles = !it.files.empty();
        it.files = std::move(files);
        if (hadFiles && it.files.empty()) continue;
        if (migrated) { // the old file knew no kinds or times
            it.at = now;
            if (it.HasFiles()) it.kind = !it.files[0].dir && shelfkind::IsImageName(it.files[0].path) ? ShelfKind::Image : ShelfKind::File;
            else it.kind = shelfkind::Classify(it.text, it.rgb);
        }
        if (opts.clearStart && !it.Kept()) continue;
        if(it.collection&&!FindCollection(it.collection))it.collection=0;
        it.id = nextId++;
        items.push_back(std::move(it));
        if (migrated) LookAll(items.back()); // nor which of them were folders
    }
    // A partial or older manifest cannot establish that omitted assets are
    // orphans. Preserve them until an explicit reset or nonpersistent sweep.
    if (migrated || opts.clearStart) Save(migrated);
}

void Shelf::SetKeep(bool on) {
    if (!turn) return;
    keep = on;
    noFile = !on; // before anything is deleted: a save under way sees it and cleans up after itself
    SaveNum(kKeepVal, on ? 1 : 0);
    if (on) {
        Save();
        return;
    }
    Purge();
    std::wstring dir = shelfio::Dir();
    if (dir.empty()) return;
    safefile::Remove(dir + kDatName); // nothing of the shelf stays on disk
    DeleteAll(dir, kAsides);
    safefile::Remove(dir + kOldName);
}

void ShelfWipe() {
    auto mutex = safefile::Own(CreateMutexW(nullptr, FALSE, verification::Active() ? (L"Local\\CoveCheckShelfStore-" + std::to_wstring(GetCurrentProcessId())).c_str() : L"Local\\CovePreviewShelfStore"));
    const DWORD wait = mutex ? WaitForSingleObject(mutex.get(), 0) : WAIT_FAILED;
    if (wait != WAIT_OBJECT_0 && wait != WAIT_ABANDONED) return;
    struct Release { HANDLE h; ~Release() { ReleaseMutex(h); } } release{mutex.get()};
    std::wstring dir = shelfio::Dir();
    noFile = true; // a save may be on its way
    if (dir.empty()) return;
    safefile::Remove(dir + kDatName);
    safefile::Remove(dir + kDatName + std::wstring(L".tmp"));
    DeleteAll(dir, kAsides);
    safefile::Remove(dir + kOldName);
    WipeDirs(shelfio::FilesDir());
    safefile::Remove(shelfio::FilesDir(), true);
    DeleteAll(shelfio::ImageDir(), L"*");
    safefile::Remove(shelfio::ImageDir(), true);
    WipeTemp();
}

namespace shelfio {
void Sweep(bool images) { // at launch: last run's temp copies, and while not keeping, every image, long text and file it held
    WipeTemp();
    const auto dir = Dir();
    if (!images || dir.empty() || HasAside(dir)) return;
    for (auto name : {kDatName, kOldName}) {
        if (GetFileAttributesW((dir + name).c_str()) != INVALID_FILE_ATTRIBUTES || GetLastError() != ERROR_FILE_NOT_FOUND) return;
    }
    DeleteAll(ImageDir(), L"*.img");
    DeleteAll(ImageDir(), L"*.txt");
    WipeDirs(FilesDir());
}
bool Kept() { return ReadNum(kKeepVal, 0) != 0; }
}

}
