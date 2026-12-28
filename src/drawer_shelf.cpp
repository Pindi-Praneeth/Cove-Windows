// The island as a drop target: files and text dragged onto the top strip, the pill or the open panel land on the shelf page.
#include "drawer.h"
#include "safe_move.h"
#include "cove.h"
#include "verification.h"
#include "shelf_impl.h"
#include "deskpill.h"

#include <ole2.h>
#include <shellapi.h>
#include <shlobj.h>

#include <algorithm>
#include <shobjidl.h>

#include <vector>

#include "glyphs.h"

namespace {
constexpr UINT kPasteDelayMs = 60; // the app in front settles with the keyboard before ctrl+v is sent
constexpr size_t kQueryMax = 80; // the shelf's search field

struct Second { // a convert of both loose files and the shelf's own runs as two jobs: what waits, and how the first went
    bool waits = false;
    sys::FileJob::Spec spec;
    uint32_t made = 0, failed = 0;
    std::wstring error;
} second; // one panel, one job at a time

bool IsFolder(const std::wstring& path) {
    DWORD a = path.empty() ? INVALID_FILE_ATTRIBUTES : GetFileAttributesW(path.c_str());
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
}

}

void Drawer::EndShelfCaptureCue() {
    KillTimer(hwnd,kShelfCaptureCueTimer);
    shelfCueAt=0;
    if(shelfMainCueAt){shelfMainCueAt=0;Redraw();}
    if(desk)desk->SetShelfCaptureCue(0);
    for(auto& d:extraDesks)if(d)d->SetShelfCaptureCue(0);
}

void Drawer::ShelfCaptureCue() {
    if(Unseen()||hidden||fullApp||overFull||model.quiet||alarmBanner||peeking||dragging||dragSelf||
       stage||studio||shotPick||shotEdit||tourStep>=0||newsView)return;
    const ULONGLONG at=GetTickCount64();
    if(sys::shelfcue::Coalesced(shelfCueAt,at))return; // a burst never extends the cue
    if(shelfCueAt)EndShelfCaptureCue();
    if(opened&&IsWindowVisible(hwnd)&&!model.settingsOpen&&!model.btOpen&&!model.wifiOpen&&!model.calOpen&&!model.mixerOpen){
        shelfMainCueAt=at;shelfMainCueOpen=true;Redraw();
    }else if(!opened){
        // Match the actual foreground/cursor screen if several islands are
        // visible. Fall back to the sole visible island, not a new surface.
        const HWND foreground=GetForegroundWindow();
        HMONITOR cueMonitor=foreground?MonitorFromWindow(foreground,MONITOR_DEFAULTTONEAREST):mon;
        DeskPill* owner=nullptr;
        auto choose=[&](DeskPill* p){if(p&&p->ShelfCueEligible()&&p->Screen()==cueMonitor)owner=p;};
        choose(desk.get());for(auto& p:extraDesks)choose(p.get());
        if(!owner&&!model.deskEveryScreen&&desk&&desk->ShelfCueEligible())owner=desk.get();
        if(owner&&!FullOn(owner->Screen()))owner->SetShelfCaptureCue(at);
        else if(island&&islandLook&&IsWindowVisible(hwnd)&&(!model.deskEveryScreen||mon==cueMonitor)){
            shelfMainCueAt=at;shelfMainCueOpen=false;Redraw();
        }else return; // intentionally quiet when compact island is hidden
    }else return;
    shelfCueAt=at;
    // One-shot expiration wakes one final clear frame; no idle polling.
    if(!SetTimer(hwnd,kShelfCaptureCueTimer,static_cast<UINT>(sys::shelfcue::kCueMs),nullptr))EndShelfCaptureCue();
}

struct Drawer::DropSink final : IDropTarget {
    explicit DropSink(Drawer* owner) : d(owner) {
        CoCreateInstance(CLSID_DragDropHelper, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&helper)); // the shell keeps drawing the drag image over us
    }

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** out) override {
        if (!out) return E_POINTER;
        if (riid == IID_IUnknown || riid == IID_IDropTarget) {
            *out = static_cast<IDropTarget*>(this);
            AddRef();
            return S_OK;
        }
        *out = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return (ULONG)InterlockedIncrement(&refs); }
    ULONG STDMETHODCALLTYPE Release() override {
        LONG n = InterlockedDecrement(&refs);
        if (n == 0) delete this;
        return (ULONG)n;
    }

    HRESULT STDMETHODCALLTYPE DragEnter(IDataObject* data, DWORD, POINTL pt, DWORD* effect) override {
        context = {};
        const bool eligible=(*effect & DROPEFFECT_COPY) && d && !d->dragSelf && sys::Shelf::Accepts(data);
        if(eligible)context=sys::Shelf::ObserveDragContext();
        ok=eligible&&d->DropEnter();
        *effect = ok ? DROPEFFECT_COPY : DROPEFFECT_NONE;
        Track(pt);
        POINT p = {pt.x, pt.y};
        if (helper && d) helper->DragEnter(d->hwnd, data, &p, *effect); // d is gone once the drawer is: ole may still call in
        return S_OK;
    }
    void Track(POINTL pt) {
        if (!d || !ok) return;
        POINT p = {pt.x, pt.y};
        ScreenToClient(d->hwnd, &p);
        D2D1_POINT_2F org = d->BodyOrg((std::clamp)(d->spring.value, 0.0f, d->Depth() + d->overshoot));
        float x = p.x / d->scale - org.x, y = p.y / d->scale - org.y;
        auto& m = d->model;
        if (m.dropX == x && m.dropY == y) return;
        m.dropX = x;
        m.dropY = y;
        d->Redraw();
    }
    HRESULT STDMETHODCALLTYPE DragOver(DWORD, POINTL pt, DWORD* effect) override {
        Track(pt);
        *effect = ok && d && d->opened && d->page==kShelfPage && d->model.shelfHot && !d->dragSelf && (*effect & DROPEFFECT_COPY) ? DROPEFFECT_COPY : DROPEFFECT_NONE;
        POINT p = {pt.x, pt.y};
        if (helper) helper->DragOver(&p, *effect);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE DragLeave() override {
        if (helper) helper->DragLeave();
        if (ok && d) d->DropLeave();
        ok = false;context={};
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Drop(IDataObject* data, DWORD, POINTL pt, DWORD* effect) override {
        bool accepted = ok && d && d->opened && d->page==kShelfPage && d->model.shelfHot && !d->dragSelf && (*effect & DROPEFFECT_COPY) && d->DropDone(data,context);
        if (!accepted && ok && d) d->DropLeave();
        *effect = accepted ? DROPEFFECT_COPY : DROPEFFECT_NONE;
        POINT p = {pt.x, pt.y};
        if (helper) helper->Drop(data, &p, *effect);
        ok = false;context={};
        return S_OK;
    }

    Drawer* d; // cleared before the drawer goes, ole may still hold a reference
    LONG refs = 1;
    bool ok = false; // this drag carries something the shelf takes
    sys::Shelf::DragContext context;
    ComPtr<IDropTargetHelper> helper;
};

// Exercise the registered target directly with a Shell item. No global drag,
// cursor movement, clipboard write or existing document participates.
int Drawer::VerifyShelf() {
    auto& shelf = model.shelf;
    if (!verification::Active() || !drop || !shelf.Items().empty()) return 10;
    // Exercise native icon extraction using this executable only, no clipboard
    // or installed third-party software. A non-local path must be refused.
    wchar_t executable[32768]{};
    const DWORD executableLength=GetModuleFileNameW(nullptr,executable,static_cast<DWORD>(sizeof(executable)/sizeof(executable[0])));
    if(!executableLength||executableLength>=sizeof(executable)/sizeof(executable[0]))return 74;
    const auto icon=sys::shelfio::ReadOwnerIcon(std::wstring(executable,executableLength));
    if(!icon||icon->size()!=32u*32u||!std::any_of(icon->begin(),icon->end(),[](uint32_t pixel){return (pixel>>24)!=0;}))return 75;
    if(sys::shelfio::ReadOwnerIcon(L"\\\\invalid-server\\share\\firefox.exe"))return 76;
    const std::wstring path = verification::root + L"\\original.txt";
    constexpr char bytes[] = "Cove temporary reference check";
    HANDLE out = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (out == INVALID_HANDLE_VALUE) return 11;
    DWORD n = 0;
    bool wrote = WriteFile(out, bytes, sizeof(bytes), &n, nullptr) && n == sizeof(bytes);
    CloseHandle(out);
    if (!wrote) return 12;
    ComPtr<IShellItem> item;
    ComPtr<IDataObject> data;
    if (FAILED(SHCreateItemFromParsingName(path.c_str(), nullptr, IID_PPV_ARGS(&item))) ||
        FAILED(item->BindToHandler(nullptr, BHID_DataObject, IID_PPV_ARGS(&data)))) return 13;
    POINTL pt{0, 0};
    DWORD effect = DROPEFFECT_MOVE;
    drop->DragEnter(data.Get(), 0, pt, &effect);
    if (effect != DROPEFFECT_NONE || model.shelfHot) return 14;
    drop->DragLeave();
    const int beforeDragPage=page;
    const bool beforeDragOpen=opened;
    effect = DROPEFFECT_COPY | DROPEFFECT_MOVE;
    drop->DragEnter(data.Get(), 0, pt, &effect);
    if (effect != DROPEFFECT_COPY || !model.shelfHot) return 15;
    drop->DragLeave();
    if (model.shelfHot || shelfDragActive || opened!=beforeDragOpen || page!=beforeDragPage || !shelf.Items().empty()) return 16;
    for(int cycle=0;cycle<50;++cycle){
        effect=DROPEFFECT_COPY|DROPEFFECT_MOVE;
        drop->DragEnter(data.Get(),0,pt,&effect);
        if(effect!=DROPEFFECT_COPY||!model.shelfHot)return 36;
        drop->DragLeave();
        if(model.shelfHot||shelfDragActive||opened!=beforeDragOpen||page!=beforeDragPage||!shelf.Items().empty())return 37;
    }
    effect = DROPEFFECT_COPY | DROPEFFECT_MOVE;
    drop->DragEnter(data.Get(), 0, pt, &effect);
    drop->DragOver(0, pt, &effect);
    drop->Drop(data.Get(), 0, pt, &effect);
    if (effect != DROPEFFECT_COPY || model.shelfHot || shelf.Items().size() != 1) return 17;
    if(shelf.TakeCaptureCue())return 60; // physical drop is not clipboard capture feedback
    if(!model.shelfSuccessAt||page!=kShelfPage||layoutGraceUntil<model.shelfSuccessAt+480)return 42;
    const auto& card = shelf.Items().front();
    if (card.files.size()!=1||card.sourceApp!=L"drop:unknown") return 33; // synthetic drop must never inherit a clipboard owner
    if (card.files.front().owned) return 34;
    // Explorer may canonicalize the temporary directory's spelling. Verify the exact
    // same underlying file (volume + file index), not a particular path spelling.
    auto identity=[](const std::wstring& file,BY_HANDLE_FILE_INFORMATION& result){
        HANDLE handle=CreateFileW(file.c_str(),FILE_READ_ATTRIBUTES,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
        if(handle==INVALID_HANDLE_VALUE)return false;
        bool ok=GetFileInformationByHandle(handle,&result)!=FALSE;
        CloseHandle(handle);return ok;
    };
    BY_HANDLE_FILE_INFORMATION original{},staged{};
    if(!identity(path,original)||!identity(card.files.front().path,staged))return 35;
    if(original.dwVolumeSerialNumber!=staged.dwVolumeSerialNumber||original.nFileIndexHigh!=staged.nFileIndexHigh||original.nFileIndexLow!=staged.nFileIndexLow)return 18;
    uint64_t id = card.id;
    shelf.Remove(id);
    if (shelf.Find(id) || shelf.Undoable() != 1) return 19;
    shelf.Undo();
    if (!shelf.Find(id)) return 20;
    shelf.Pin(id, true);
    auto all = [](const sys::ShelfItem&) { return true; };
    if (shelf.ClearWhere(all) != 0) return 21;
    shelf.Pin(id, false);
    if (shelf.ClearWhere(all) != 1) return 22;
    shelf.Purge();
    if (shelf.Undoable() || !shelf.Items().empty()) return 23;
    HANDLE in = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (in == INVALID_HANDLE_VALUE) return 24;
    char after[sizeof(bytes) + 1]{};
    bool same = ReadFile(in, after, sizeof(after), &n, nullptr) && n == sizeof(bytes) && !memcmp(after, bytes, n);
    CloseHandle(in);
    if(!same)return 25;
    const std::wstring secondFixture=verification::root+L"\\second.txt";
    if(!CopyFileW(path.c_str(),secondFixture.c_str(),TRUE))return 26;
    if(!shelf.AddFiles({path})||!shelf.AddFiles({secondFixture})||shelf.Items().size()!=2)return 27;
    if(shelf.TakeCaptureCue())return 61; // programmatic additions are not clipboard capture
    const uint64_t source=shelf.Items().front().id,destination=shelf.Items().back().id;
    shelf.SetNote(source,std::wstring(sys::Shelf::kNoteMax,L'a'));
    shelf.SetNote(destination,L"Destination");
    if(shelf.CanMerge(source,destination)||shelf.Merge(source,destination)||shelf.Items().size()!=2)return 28;
    shelf.SetNote(source,L"Source");shelf.Pin(source,true);
    if(!shelf.Merge(source,destination)||shelf.Items().size()!=1)return 29;
    const auto* stack=shelf.Find(destination);
    if(!stack||stack->note!=L"Destination | Source"||!stack->pinned||stack->files.size()!=2)return 30;
    if(!shelf.UndoStack()||!shelf.Undo()||shelf.Items().size()!=2)return 38;
    const auto* restored=shelf.Find(source);
    if(!restored||restored->note!=L"Source"||!restored->pinned||!shelf.Find(destination)||shelf.Find(destination)->note!=L"Destination")return 39;
    if(!shelf.Merge(source,destination))return 40;
    shelf.Split(destination,{});
    if(!shelf.UndoStack()||!shelf.Undo()||!shelf.Find(destination)||shelf.Find(destination)->files.size()!=2||shelf.Find(destination)->note!=L"Destination | Source")return 41;
    shelf.Split(destination,{});
    if(shelf.Items().size()!=2||std::none_of(shelf.Items().begin(),shelf.Items().end(),[](const auto& x){return x.note==L"Destination | Source";})||
        !std::all_of(shelf.Items().begin(),shelf.Items().end(),[](const auto& x){return x.pinned&&x.files.size()==1&&!x.files.front().owned;}))return 31;
    if(GetFileAttributesW(path.c_str())==INVALID_FILE_ATTRIBUTES||GetFileAttributesW(secondFixture.c_str())==INVALID_FILE_ATTRIBUTES)return 32;
    const auto workCollection=shelf.AddCollection(L"Work"),personal=shelf.AddCollection(L"Personal");
    if(!workCollection||!personal||shelf.AddCollection(L"work")||shelf.AddCollection(L" ")||shelf.Collections().size()!=2)return 43;
    const auto first=shelf.Items().front().id;
    const auto last=shelf.Items().back().id;
    if(!shelf.AssignCollection(first,workCollection)||!shelf.AssignCollection(last,personal)||shelf.CanMerge(first,last))return 44;
    if(!shelf.RenameCollection(workCollection,L"Research")||!shelf.PinCollection(workCollection,true)||!shelf.PinCollection(personal,true)||!shelf.ReorderCollection(personal,-1))return 45;
    if(shelf.Collections().front().id!=personal||shelf.FindCollection(workCollection)->name!=L"Research")return 46;
    // Use a synthetic metadata snapshot; no real clipboard, user recording, or
    // DPAPI files beyond the existing isolated fixture are touched.
    auto cards=shelf.Items();cards.front().sourceApp=L"rustyfiles";
    std::vector<sys::ShelfItem> roundtrip;
    std::vector<sys::ShelfCollection> collections;
    if(!sys::shelfio::Parse(sys::shelfio::Serialize(cards,shelf.Collections()),roundtrip,&collections)||
       roundtrip.size()!=2||collections.size()!=2||roundtrip.front().collection!=workCollection||roundtrip.front().sourceApp!=L"rustyfiles"||
       roundtrip.front().note!=cards.front().note||roundtrip.front().files.front().path!=cards.front().files.front().path||
       collections.front().id!=personal||!collections.front().pinned)return 47;
    // Multi-line v2 stacks remain a single card with every file.
    auto wide=cards;while(wide.front().files.size()<12)wide.front().files.push_back(wide.front().files.front());
    std::vector<sys::ShelfItem> expanded;
    if(!sys::shelfio::Parse(sys::shelfio::Serialize(wide,shelf.Collections()),expanded)||expanded.size()!=2||
       expanded.front().files.size()!=12||expanded.front().collection!=workCollection)return 53;
    std::vector<sys::ShelfItem> malformed;
    std::vector<sys::ShelfCollection> recovered;
    if(sys::shelfio::Parse(L"cove-shelf 20\nI\t0\t-\t1\t123\t000000\t\tfuture\n",malformed)||!malformed.empty())return 54;
    if(!sys::shelfio::Parse(L"cove-shelf 2\nI\t0\t-\t1\t123\t000000\t\tkept\t\tM\t1bad\tfixture\n"
        L"C\t2bad\t0\tInvalid\nC\t1\t0\tValid\n",malformed,&recovered)||malformed.size()!=1||
        malformed.front().collection || malformed.front().text!=L"kept" || recovered.size()!=1 || recovered.front().id!=1)return 55;
    const auto v2=sys::shelfio::Serialize(cards);
    std::vector<sys::ShelfItem> legacy;
    if(!sys::shelfio::Parse(L"cove-shelf 2\nI\t0\t-\t1\t123\t000000\tnote\told entry\n",legacy)||legacy.size()!=1||
       legacy.front().text!=L"old entry"||legacy.front().note!=L"note"||legacy.front().collection)return 48;
    legacy.clear();
    if(!sys::shelfio::Parse(v2,legacy)||legacy.size()!=2||legacy.front().files.front().path!=cards.front().files.front().path)return 49;
    shelf.Remove(first);
    if(!shelf.RemoveCollection(workCollection))return 50;
    shelf.Undo();
    if(!shelf.Find(first)||shelf.Find(first)->collection||!shelf.Find(last)||shelf.Find(last)->collection!=personal)return 50;
    if(GetFileAttributesW(path.c_str())==INVALID_FILE_ATTRIBUTES||GetFileAttributesW(secondFixture.c_str())==INVALID_FILE_ATTRIBUTES)return 51;
    if(!sys::shelfmeta::LooksSensitive(L"password=Example-secret")||!sys::shelfmeta::LooksSensitive(L"123456")||
       sys::shelfmeta::LooksSensitive(L"Daily meeting at 10")||!sys::shelfmeta::PrivateApp(L"1Password")||
       sys::shelfmeta::Source(L"C:\\Apps\\notepad.exe")!=L"notepad")return 52;
    // Known-content synthetic image fixtures, only in isolated verification root.
    auto imageCheck=[&](UINT w,UINT h,const wchar_t* name)->bool {
        const auto file=verification::root+L"\\"+name;
        std::vector<uint32_t> pixels(static_cast<size_t>(w)*h,0xFFF0F0F0u);
        for(UINT y=0;y<h;++y)for(UINT x=0;x<w;++x){
            uint32_t color=0xFFF0F0F0u;
            if(x<w/4&&y<h/4)color=0xFFFF0000u;
            else if(x>w*3/4&&y<h/4)color=0xFF00FF00u;
            else if(x<w/4&&y>h*3/4)color=0xFF0000FFu;
            else if(x>w*3/4&&y>h*3/4)color=0xFFFFFF00u;
            else if(x>w/3&&x<w*2/3&&y>h/3&&y<h*2/3&&((x/4+y/4)&1))color=0xFF111111u;
            pixels[static_cast<size_t>(y)*w+x]=color;
        }
        BITMAPFILEHEADER fh{};BITMAPINFOHEADER bi{};
        fh.bfType=0x4D42;fh.bfOffBits=static_cast<DWORD>(sizeof(fh)+sizeof(bi));
        const DWORD bytes=static_cast<DWORD>(pixels.size()*sizeof(uint32_t));
        fh.bfSize=fh.bfOffBits+bytes;
        bi.biSize=static_cast<DWORD>(sizeof(bi));bi.biWidth=static_cast<LONG>(w);bi.biHeight=-static_cast<LONG>(h);bi.biPlanes=1;bi.biBitCount=32;bi.biCompression=BI_RGB;bi.biSizeImage=bytes;
        HANDLE f=CreateFileW(file.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
        if(f==INVALID_HANDLE_VALUE)return false;
        auto write=[&](const void* data,DWORD n){DWORD got=0;return WriteFile(f,data,n,&got,nullptr)&&got==n;};
        const bool written=write(&fh,static_cast<DWORD>(sizeof(fh)))&&write(&bi,static_cast<DWORD>(sizeof(bi)))&&write(pixels.data(),bytes);
        CloseHandle(f);
        sys::Shelf::Pixels thumb,expanded;
        const bool read=written&&sys::shelfio::Preview(file,false,sys::Shelf::kImageThumbPx,thumb)&&
            sys::shelfio::Preview(file,false,sys::Shelf::kBigPx,expanded);
        DeleteFileW(file.c_str());
        if(!read||thumb.sourceW!=w||thumb.sourceH!=h||expanded.sourceW!=w||expanded.sourceH!=h||
            (std::max)(thumb.w,thumb.h)!=sys::Shelf::kImageThumbPx||(std::max)(expanded.w,expanded.h)!=sys::Shelf::kBigPx||
            !thumb.w||!thumb.h||thumb.px.size()!=static_cast<size_t>(thumb.w)*thumb.h)return false;
        const auto at=[&](UINT x,UINT y){return thumb.px[static_cast<size_t>(y)*thumb.w+x]&0xFFFFFFu;};
        return at(thumb.w/8,thumb.h/8)==0xFF0000u&&at(thumb.w*7/8,thumb.h/8)==0x00FF00u&&
            at(thumb.w/8,thumb.h*7/8)==0x0000FFu&&at(thumb.w*7/8,thumb.h*7/8)==0xFFFF00u;
    };
    if(!imageCheck(1200,400,L"shelf-wide-fixture.bmp")||!imageCheck(400,1200,L"shelf-tall-fixture.bmp"))return 56;
    // Also exercise the compact Scenes selector on the real D2D canvas. The
    // verifier runs under an isolated profile and never presents this frame.
    if(!EnsureDev()||!ctx||!canvas)return 57;
    canvas->NewFrame();
    ctx->BeginDraw();
    D2D1_MATRIX_3X2_F previous{};ctx->GetTransform(&previous);
    ctx->SetTransform(D2D1::Matrix3x2F::Identity());
    const bool scenesOk=cove::VerifySceneSelector(*canvas,model,shellNow);
    const bool tourOk=VerifyTourCoach();
    ctx->SetTransform(previous);
    if(FAILED(ctx->EndDraw())||!scenesOk)return 58;
    if(!tourOk)return 59;

    // Use the same path-only staging and Move transaction as a real drop.
    // Force the cross-drive path inside this disposable profile even on one disk.
    const auto dir = verification::root + L"\\safety";
    if (!CreateDirectoryW(dir.c_str(), nullptr)) return 60;
    const auto sourceFile = dir + L"\\source.bin", destFile = dir + L"\\result.bin";
    const auto intact = [](const std::wstring& file) {
        std::string content;
        return sys::shelfio::ReadAll(file, content, 100) && content == "sentinel";
    };
    if (!safefile::Write(sourceFile, "sentinel") || !safefile::Write(destFile, "sentinel") ||
        safefile::Write(destFile, "other") || !intact(destFile)) return 61;
    {
        safefile::Stage output;
        if (!output.Begin(destFile) || !CopyFileW(destFile.c_str(), output.path.c_str(), TRUE) ||
            output.Publish() || !intact(destFile)) return 62;
    }
    sys::FileJob::Run collision;
    if (sys::filejob::MoveAcross(sourceFile, destFile, collision) || !intact(sourceFile) || !intact(destFile)) return 63;
    const auto freshFile = dir + L"\\fresh.bin";
    sys::FileJob::Run copied;
    if (!sys::filejob::MoveAcross(sourceFile, freshFile, copied) || !intact(freshFile) ||
        GetFileAttributesW(sourceFile.c_str()) != INVALID_FILE_ATTRIBUTES) return 64;
    {
        auto ads = safefile::Own(CreateFileW((freshFile + L":extra").c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, 0, nullptr));
        if (!ads) return 65;
    }
    sys::FileJob::Run streams;
    if (sys::filejob::MoveAcross(freshFile, sourceFile, streams) || !intact(freshFile)) return 66;
    if (sys::shelfio::Held(sys::shelfio::FilesDir() + L"\\Dropped 2026-01-01 000000\\..\\outside.txt")) return 67;
    sys::shelfio::DiscardCreated(destFile);
    if (!intact(destFile)) return 68;
    const auto tree = dir + L"\\folder", copyTree = dir + L"\\moved";
    if (!CreateDirectoryW(tree.c_str(), nullptr) || !safefile::Write(tree + L"\\child", "sentinel")) return 69;
    {
        auto blocked = safefile::Open(tree + L"\\child", false, GENERIC_READ, 0);
        sys::FileJob::Run partial;
        if (!blocked || sys::filejob::MoveAcross(tree, copyTree, partial)) return 70;
    }
    sys::FileJob::Run complete;
    if (!intact(tree + L"\\child") || !sys::filejob::MoveAcross(tree, copyTree, complete) || !intact(copyTree + L"\\child")) return 71;
    const auto link = dir + L"\\link";
    if (CreateSymbolicLinkW(link.c_str(), copyTree.c_str(), SYMBOLIC_LINK_FLAG_DIRECTORY)) {
        sys::FileJob::Run linked;
        if (sys::filejob::MoveAcross(link, tree, linked) || safefile::Remove(link + L"\\child") || !intact(copyTree + L"\\child")) return 72;
        RemoveDirectoryW(link.c_str());
    } else if (GetLastError() != ERROR_PRIVILEGE_NOT_HELD) return 73;
    // Exercise the production frame gate and one-shot handoff (CI suppresses
    // external launching). A callback while rendering cannot dispatch or draw.
    const auto launches=verification::deferredSettingsLaunches;
    pendingSettingsUri=L"ms-settings:network-wifi";
    frameActive=true;
    Frame();
    if(!frameAgain||pendingSettingsUri.empty()||verification::deferredSettingsLaunches!=launches){frameActive=false;return 77;}
    frameActive=false;
    Frame();
    if(frameActive||frameAgain||!pendingSettingsUri.empty()||verification::deferredSettingsLaunches!=launches+1)return 78;
    Frame();
    if(verification::deferredSettingsLaunches!=launches+1)return 79;
    // Bad/unsupported Wi-Fi auth fails before any WLAN operation. Enter must
    // queue the same handoff used by the Join button, never call the shell.
    sys::WifiNet invalidAuth{};
    invalidAuth.raw="cove-invalid-auth-fixture";
    invalidAuth.ssid=L"Fixture";
    auto priorNets=std::move(model.wifiNets);
    model.wifiNets.push_back(invalidAuth);
    model.AskPass(invalidAuth);
    model.passEdit=L"fixture-only-password";
    frameActive=true;
    Handle(WM_KEYDOWN,VK_RETURN,0);
    const bool deferredJoin=pendingSettingsUri==L"ms-availablenetworks:"&&pendingSettingsDismiss&&
        model.passEdit.empty()&&!model.passFocus&&verification::deferredSettingsLaunches==launches+1;
    // Display messages can be dispatched synchronously during a frame; no
    // Canvas release yet, and full display change dominates DPI-only changes.
    const auto beforeCanvas=canvas.get();
    Handle(WM_DPICHANGED,0,0);
    const bool dpiDeferred=pendingDisplayChange==WM_DPICHANGED&&canvas.get()==beforeCanvas;
    Handle(WM_DISPLAYCHANGE,0,0);
    Handle(WM_DPICHANGED,0,0);
    const bool displayDeferred=pendingDisplayChange==WM_DISPLAYCHANGE&&canvas.get()==beforeCanvas;
    frameActive=false;
    model.wifiNets=std::move(priorNets);
    if(!deferredJoin||!dpiDeferred||!displayDeferred)return 82;
    Frame();
    if(!pendingSettingsUri.empty()||pendingSettingsDismiss||pendingDisplayChange||
       verification::deferredSettingsLaunches!=launches+2)return 83;
    MSG deferred{};
    if(!PeekMessageW(&deferred,hwnd,WM_DISPLAYCHANGE,WM_DISPLAYCHANGE,PM_REMOVE))return 84;
    // Old queued WM_HOTKEY arrow messages must no longer navigate or
    // steal a focused application's keyboard even if the panel is open.
    const int pageBeforeArrow=page;
    const bool wasOpen=opened;
    opened=true;
    Handle(WM_HOTKEY,0x52A1,0);
    const bool previousIgnored=page==pageBeforeArrow;
    Handle(WM_HOTKEY,0x52A2,0);
    opened=wasOpen;
    if(!previousIgnored||page!=pageBeforeArrow)return 85;
    // Real DPAPI encryption roundtrip on synthetic marker; no user clipboard.
    const std::string marker="Cove synthetic DPAPI proof 0510";
    std::string cipher,plain;
    if(!sys::shelfio::Protect(marker,cipher)||cipher.empty()||cipher.find(marker)!=std::string::npos||
       !sys::shelfio::Unprotect(cipher,plain)||plain!=marker)return 80;
    if(sys::shelfio::Unprotect(cipher.substr(0,cipher.size()/2),plain))return 81;
    // Simulate the real deactivation callback without activating another
    // application or relying on physical cursor location. Keep this fixture
    // last: the isolated process exits after VerifyShelf.
    if(!shelf.VerifyCapturePrivacy())return 86;
    const auto priorContext=model.contextualIsland;
    const bool priorPin=pinNow,priorOpen=opened;
    const int priorPage=page;
    model.contextualIsland=1;pinNow=false;opened=true;page=Model::kPgFind;
    tourStep=-1;
    model.field=Model::kFieldCommand;model.fieldEdit=L"all commands";typing=true;
    Handle(WM_CHAR,1,0); // Ctrl+A: edit the query rather than clear a different field
    Handle(WM_CHAR,L't',0);Handle(WM_CHAR,L'e',0);Handle(WM_CHAR,8,0);
    if(model.fieldEdit!=L"t"||model.field!=Model::kFieldCommand)return 87;
    frameActive=true;
    Handle(WM_ACTIVATE,WA_INACTIVE,reinterpret_cast<LPARAM>(hwnd)); // own window, keep editing
    const bool ownRetained=model.field==Model::kFieldCommand&&!findDismissPending;
    Handle(WM_ACTIVATE,WA_INACTIVE,0); // external activation with no next HWND
    const bool externalDeferred=model.field==Model::kFieldNone&&!typing&&!keys&&findDismissPending&&opened;
    frameActive=false;
    if(!ownRetained||!externalDeferred)return 88;
    Frame();
    if(opened||findDismissPending||findFocusRequested)return 89;
    // Pinned legacy drawer keeps the query but loses the active caret;
    // a later deliberate selection requests focus again.
    model.contextualIsland=0;pinNow=true;opened=true;page=Model::kPgFind;
    model.field=Model::kFieldCommand;model.fieldEdit=L"themes";typing=true;
    Handle(WM_ACTIVATE,WA_INACTIVE,0);
    if(!opened||model.field!=Model::kFieldNone||typing||findDismissPending||model.fieldEdit!=L"themes")return 90;
    SetPage(Model::kPgFind);
    if(!findFocusRequested||model.field!=Model::kFieldCommand)return 91;
    Handle(WM_ACTIVATE,WA_INACTIVE,0);
    if(!opened||findFocusRequested||model.field!=Model::kFieldNone||typing)return 92;
    model.contextualIsland=priorContext;pinNow=priorPin;opened=priorOpen;page=priorPage;
    return 0;
}

void Drawer::StartShelf() {
    if (drop) return;
    drop = new DropSink(this);
    if (FAILED(RegisterDragDrop(hwnd, drop))) { // ole not up on this thread: the shelf still works, it just can't be dropped on
        drop->d = nullptr;
        drop->Release();
        drop = nullptr;
    }
}

void Drawer::StopShelf() {
    if (!drop) return;
    RevokeDragDrop(hwnd);
    drop->d = nullptr;
    drop->Release();
    drop = nullptr;
}

bool Drawer::DropEnter(bool handoff) {
    if (hidden || stage || dragSelf || !model.HasPage(kShelfPage)) return false; // a game has the screen, the fullscreen player is up, or the shelf page was taken off
    KillTimer(hwnd,kShelfHandoffTimer);
    if(!shelfDragActive){model.shelfSuccessAt=model.shelfCancelAt=0;shelfDragActive=true;shelfWasOpen=opened;shelfWasAuto=pageAuto;shelfPreviousPage=page;shelfTargetActive=false;}
    if(!handoff)shelfTargetActive=true;
    KillTimer(hwnd, kHoverTimer);
    KillTimer(hwnd, kCloseTimer);
    armed = false;
    if (!opened) { // closed: it drops open straight onto the shelf, no slide from another page
        if (page != kShelfPage) prevPage = page, page = kShelfPage, pageT = 1, pageAuto = true;
        pageSet = true; // a fixed opening page picked in settings mustn't take the drop's place
        Open();
    } else {
        AutoPage(kShelfPage);
    }
    model.dropX = model.dropY = -1;
    if(opened&&!model.shelfHot)model.shelfDropAt=GetTickCount64();
    model.shelfHot = opened; // lit only if the panel really came down
    if(!opened) DropLeave();
    Redraw();
    return opened;
}

void Drawer::DropHandoffLeave() {
    if(shelfDragActive&&!shelfTargetActive) SetTimer(hwnd,kShelfHandoffTimer,220,nullptr);
}

void Drawer::DropLeave() {
    KillTimer(hwnd,kShelfHandoffTimer);
    model.shelfHot=false;model.dropX=model.dropY=-1;shelfTargetActive=false;
    if(shelfDragActive){
        const bool wasOpen=shelfWasOpen,wasAuto=shelfWasAuto;
        const int restore=shelfPreviousPage;
        shelfDragActive=false;
        if(wasOpen&&restore==kShelfPage&&page==kShelfPage&&!model.InstantMotion())model.shelfCancelAt=GetTickCount64();
        if(page==kShelfPage && restore!=page && model.HasPage(restore)) SetPage(restore);
        pageAuto=wasAuto;
        if(!wasOpen && opened){Close();return;}
    }
    if(opened&&!MouseIn()&&!Pinned())SetTimer(hwnd,kCloseTimer,(UINT)cfg.closeMs,nullptr);
    Redraw();
}

bool Drawer::DropDone(IDataObject* data,const sys::Shelf::DragContext& context) {
    model.shelfHot = false;
    bool accepted = model.shelf.Add(data,context);
    if(accepted){model.shelfSuccessAt=GetTickCount64();layoutGraceUntil=std::max(layoutGraceUntil,model.shelfSuccessAt+550);KillTimer(hwnd,kShelfHandoffTimer);shelfDragActive=shelfTargetActive=false;}
    if (std::wstring word = model.shelf.TakeNews(); !word.empty()) ShelfToast(word.c_str());
    else if (accepted) ShelfToast(L"Added to Shelf");
    TrackLeave();
    if (!MouseIn()) SetTimer(hwnd, kCloseTimer, accepted&&!model.InstantMotion()?std::max((UINT)cfg.closeMs,550u):(UINT)cfg.closeMs, nullptr);
    Redraw();
    return accepted;
}

void Drawer::ShelfOut() {
    uint64_t id = model.shelfDrag;
    model.shelfDrag = 0;
    if (!id || !opened) return;
    if (GetCapture() == hwnd) ReleaseCapture(); // ole's drag loop takes the mouse from here
    dragSelf = true;
    sys::DropChoice choice;
    std::vector<size_t> picks = model.shelfPicks;
    const sys::ShelfItem* it = model.shelf.Find(id);
    bool offer = it && it->HasFiles() && !model.fileJob.Busy(); // one job at a time: while one runs, windows' drop only
    if (offer) {
        choice.canMove = std::any_of(it->files.begin(), it->files.end(), [](const sys::ShelfFile& f) { return !f.owned; });
        int media = sys::FileJob::kNoMedia;
        for (const auto& f : it->files) {
            int m = f.dir ? sys::FileJob::kNoMedia : f.owned ? sys::FileJob::kPicture : sys::FileJob::MediaOf(f.path);
            media = &f == &it->files[0] || m == media ? m : sys::FileJob::kNoMedia;
        }
        for (int f = 0; f < sys::FileJob::kFormats && media != sys::FileJob::kNoMedia; ++f)
            if (sys::FileJob::Fits(media, f) && sys::FileJob::CanMake(f) &&
                !std::all_of(it->files.begin(), it->files.end(), [&](const sys::ShelfFile& sf) { return !sf.owned && sys::FileJob::FormatOf(sf.path) == f; })) // already that: nothing to make
                choice.formats.push_back(f);
        Theme t = Shell();
        auto rgb = [](const Color& c) { return (uint32_t)(c.r * 255 + 0.5f) << 16 | (uint32_t)(c.g * 255 + 0.5f) << 8 | (uint32_t)(c.b * 255 + 0.5f); };
        choice.back = rgb(t.cardHi.Mix(t.bg, 0.3f)), choice.text = rgb(t.text), choice.accent = rgb(t.accent);
    }
    model.shelf.DragOut(id, picks, hwnd, offer ? &choice : nullptr); // returns once it's dropped or called off
    model.shelfPicks.clear();
    dragSelf = false;
    if (choice.landed) ShelfLand(id, picks, choice);
    if (!MouseIn()) SetTimer(hwnd, kCloseTimer, (UINT)cfg.closeMs, nullptr);
    Redraw();
}

HWND Drawer::ShelfFocusedControl(HWND top) {
    if(!top||!IsWindow(top))return nullptr;
    const DWORD thread=GetWindowThreadProcessId(top,nullptr);
    GUITHREADINFO info{};info.cbSize=sizeof(info);
    if(!thread||!GetGUIThreadInfo(thread,&info)||!info.hwndFocus||GetAncestor(info.hwndFocus,GA_ROOT)!=top)return nullptr;
    return info.hwndFocus;
}

void Drawer::CancelShelfPaste() {
    KillTimer(hwnd,kPasteTimer);
    pasteTo=pasteFocus=nullptr;
    pasteSequence=0;
}

bool Drawer::FinishShelfPaste(HWND foreground, DWORD currentSequence, bool keysClear, decltype(&SendInput) sendKeys) {
    const HWND to=pasteTo, focus=pasteFocus;
    const DWORD sequence=pasteSequence;
    CancelShelfPaste(); // consume before calling out, even for a stale timer or rejected paste
    if (!keysClear || !to || to==hwnd || !IsWindowVisible(to) || IsIconic(to) ||
        !IsWindowEnabled(to) || !IsWindowVisible(focus) || !IsWindowEnabled(focus) ||
        !sys::shelfmeta::SafePaste(IsWindow(to)!=FALSE,IsWindow(focus)!=FALSE,foreground==to,
            ShelfFocusedControl(to)==focus,sequence!=0 && currentSequence==sequence)) return false;

    INPUT in[4]{};
    for (auto& event : in) event.type=INPUT_KEYBOARD;
    in[0].ki.wVk=in[3].ki.wVk=VK_CONTROL;
    in[1].ki.wVk=in[2].ki.wVk='V';
    in[2].ki.dwFlags=in[3].ki.dwFlags=KEYEVENTF_KEYUP;
    const UINT sent=sendKeys(4,in,sizeof(INPUT));
    // A blocked send (including UIPI) stays copy-only. Never retry key downs.
    // A partial prefix may have left our Ctrl or V down. Release only those keys.
    if (sent==2) sendKeys(2,in+2,sizeof(INPUT));
    else if (sent==1 || sent==3) sendKeys(1,in+3,sizeof(INPUT));
    return sent==4;
}

void Drawer::ShelfPaste() {
    CancelShelfPaste();
    // Quick Shelf is anchored to the original field, not the foreground at Enter.
    HWND front = quickShelfActive ? quickShelfTarget : GetForegroundWindow();
    if(!quickShelfActive && front==hwnd)front=typing?typingFrom:keys?keysFrom:nullptr;
    HWND focus=quickShelfActive ? quickShelfFocus : ShelfFocusedControl(front);
    const HWND active=GetForegroundWindow();
    const bool mayPaste=opened && page==kShelfPage && (active==hwnd || active==front);
    uint64_t id = model.shelfPaste;
    model.shelfPaste = 0;
    auto how = (sys::Shelf::CopyHow)model.shelfPasteHow;
    bool ok = id && model.shelf.Copy(id, how, model.shelfPicks);
    model.shelfPicks.clear();
    if (!ok) return;
    AfterShelfCopy(mayPaste ? front : nullptr, focus, GetClipboardSequenceNumber());
}

void Drawer::AfterShelfCopy(HWND front, HWND focus, DWORD sequence) {
    model.shelfField = Model::kShelfNone;
    Close(); // hands the keyboard back first, then the paste lands where the user was
    if (!front || !focus || !IsWindow(front) || !IsWindow(focus) || front == hwnd || !sequence) return; // copy-only
    pasteTo = front;pasteFocus=focus;pasteSequence=sequence;
    if (!SetTimer(hwnd,kPasteTimer,kPasteDelayMs,nullptr)) CancelShelfPaste();
}

void Drawer::ShelfSend() {
    Model::ShelfSend s = std::move(model.shelfSend);
    model.shelfSend = {};
    if (!s.id || model.fileJob.Busy()) return;
    sys::FileJob::Spec spec;
    spec.kind = (sys::FileJob::Kind)s.kind;
    spec.format = s.format;
    spec.maxSide = s.maxSide;
    std::vector<std::wstring> loose, own; // the user's files, and what only the shelf has
    if (const sys::ShelfItem* it = model.shelf.Find(s.id)) {
        std::vector<bool> want(it->files.size(), s.picks.empty());
        for (size_t p : s.picks)
            if (p < want.size()) want[p] = true;
        for (size_t i = 0; i < want.size(); ++i)
            if (want[i])
                for (auto& path : model.shelf.Paths(s.id, {i})) {
                    (sys::Shelf::Own(path) ? own : loose).push_back(path);
                    spec.from.push_back(std::move(path));
                }
    }
    if (spec.from.empty()) {
        ShelfToast(L"Its files aren't there any more");
        Redraw();
        return;
    }
    auto ask = [&] { // windows' folder picker; empty: called off
        if (GetCapture() == hwnd) ReleaseCapture();
        KillTimer(hwnd, kCloseTimer);
        return sys::FileJob::PickFolder(hwnd);
    };
    second = {};
    if (IsFolder(s.to)) {
        spec.to = s.to;
    } else if (spec.kind != sys::FileJob::kConvert) { // no explorer window in front, or it closed since
        spec.to = ask();
        if (spec.to.empty()) return;
    } else if (!own.empty() && !loose.empty() && spec.format == sys::FileJob::kPdf) { // one pdf of them all: beside the first that's somewhere
        spec.to = loose[0].substr(0, loose[0].find_last_of(L'\\'));
    } else if (!own.empty()) { // beside the shelf's own copy is a folder that gets emptied: downloads instead. the rest go beside their originals
        std::wstring down = sys::Shelf::Downloads();
        if (!IsFolder(down)) down = ask();
        if (down.empty()) return;
        if (loose.empty()) {
            spec.to = down;
        } else {
            second.spec = spec;
            second.spec.to = down;
            second.spec.from = std::move(own);
            second.waits = true;
            spec.from = std::move(loose);
        }
    }
    if (!model.fileJob.Start(std::move(spec), hwnd, WM_APP_FILEJOB)) {
        second = {};
        ShelfToast(L"That couldn't start");
    }
    Redraw();
}

void Drawer::ShelfLand(uint64_t id, const std::vector<size_t>& picks, const sys::DropChoice& c) {
    std::wstring to = sys::FileJob::FolderAt(c.at, hwnd);
    if (to.empty()) {
        Peek(L"Nowhere to put it", L"Let go over a folder or the desktop", glyph::Close, kShelfPage);
        return;
    }
    static const int kKinds[sys::DropChoice::kModes] = {sys::FileJob::kCopy, sys::FileJob::kCopy, sys::FileJob::kMove, sys::FileJob::kZip, sys::FileJob::kConvert};
    model.shelfSend = {id, kKinds[c.mode], c.formats.empty() ? 0 : c.formats[(size_t)c.format], 0, to, picks}; // a convert lands where it was let go too
    ShelfSend();
}

void Drawer::FileJobNews() {
    sys::FileJob::State s = model.fileJob.Now();
    if (!s.done) {
        if (opened && page == kShelfPage) Redraw(); // the bar
        return;
    }
    for (const auto& [from, to] : s.moved) model.shelf.Relocate(from, to);
    if (!s.made.empty()) model.shelf.AddFiles(s.made); // zips and converted pictures land as new cards
    if (second.waits && !s.cancelled) { // the first half is done: the other one goes on, and the word comes once
        second.waits = false;
        second.made = (uint32_t)s.made.size(), second.failed = s.failed, second.error = s.error;
        uint32_t left = (uint32_t)second.spec.from.size();
        model.fileJob.Seen();
        if (model.fileJob.Start(std::move(second.spec), hwnd, WM_APP_FILEJOB)) {
            Redraw();
            return;
        }
        second.made = 0, second.failed = left; // what's in s is already counted
        second.error = L"that couldn't start";
    }
    uint32_t good = (s.files > s.failed ? s.files - s.failed : 0) + second.made, made = (uint32_t)s.made.size() + second.made;
    if (s.kind == sys::FileJob::kMove) good = uint32_t(s.moved.size());
    bool both = second.made && !s.to.empty();
    s.failed += second.failed;
    if (s.error.empty()) s.error = second.error;
    second = {};
    std::wstring where = s.to.empty() ? L"" : s.to.substr(s.to.find_last_of(L'\\') + 1);
    if (where.empty()) where = s.to;
    auto many = [](uint32_t n, const wchar_t* one, const wchar_t* more) { return n == 1 ? std::wstring(L"1 ") + one : std::to_wstring(n) + L" " + more; };
    std::wstring title, detail;
    int icon = glyph::Check;
    if (s.cancelled) {
        title = L"Stopped";
        detail = s.kind == sys::FileJob::kMove ? L"Check both locations for partial copies" : good ? many(good, L"file was done before it stopped", L"files were done before it stopped") : L"Nothing was changed";
        icon = glyph::Close;
    } else if (good == 0 && s.failed) {
        static const wchar_t* const kFailed[] = {L"Couldn't copy that", L"Couldn't move that", L"Couldn't zip that", L"Couldn't convert that"};
        title = kFailed[(std::clamp)((int)s.kind, 0, 3)];
        detail = s.error;
        icon = glyph::Close;
    } else {
        switch (s.kind) {
        case sys::FileJob::kCopy: title = L"Copied " + many(good, L"file", L"files"), detail = L"Into " + where; break;
        case sys::FileJob::kMove: title = L"Moved " + many(good, L"file", L"files"), detail = L"Into " + where + L", the shelf follows them"; break;
        case sys::FileJob::kZip:
            title = L"Zipped " + many(good, L"file", L"files");
            detail = s.made.empty() ? where : s.made[0].substr(s.made[0].find_last_of(L'\\') + 1) + L", on the shelf now";
            break;
        default:
            title = L"Made " + many(made, L"new file", L"new files");
            detail = both ? L"Beside the originals and into " + where + L", and on the shelf" : s.to.empty() ? L"Beside the originals, and on the shelf" : L"Into " + where + L", and on the shelf";
            break;
        }
        if (s.failed) detail = many(s.failed, L"didn't: ", L"didn't, the first: ") + s.error; // some went, some didn't: the reason matters more
        icon = s.kind == sys::FileJob::kConvert ? glyph::Image : glyph::Folder;
    }
    model.fileJob.Seen();
    bool say = s.failed || s.cancelled || (s.kind == sys::FileJob::kConvert && !s.to.empty()); // into a folder nobody picked: it's named
    if (opened && page == kShelfPage) ShelfToast((title + (say ? L"  ·  " + detail : L"")).c_str());
    else Peek(title, detail, icon, kShelfPage);
    Redraw();
}

void Drawer::ShelfKey(WPARAM wp) {
    wchar_t ch = (wchar_t)wp;
    bool collection=model.shelfField==Model::kShelfCollection;
    bool note = model.shelfField == Model::kShelfNote;
    std::wstring& s = note||collection ? model.shelfEdit : model.shelfQuery;
    size_t cap = collection?sys::shelfmeta::kCollectionNameMax:note ? sys::Shelf::kNoteMax : kQueryMax;
    if(ch==1){s.clear();} // Ctrl+A: replace the current name/query
    else if (ch == 26&&!collection) { // ctrl+z: a card taken off comes back
        model.shelf.AskUndo();
    } else if (ch == 22) { // ctrl+v, the first line
        for (wchar_t c : sys::ClipText()) {
            if (c == L'\r' || c == L'\n') break;
            if (c >= 32 && s.size() < cap) s += c;
        }
    } else if (ch == 8) {
        if (!s.empty()) s.pop_back();
    } else if (ch == 127) { // ctrl+backspace: the last word
        while (!s.empty() && s.back() == L' ') s.pop_back();
        while (!s.empty() && s.back() != L' ') s.pop_back();
    } else if (ch >= 32 && s.size() < cap) {
        s += ch;
    }
}
