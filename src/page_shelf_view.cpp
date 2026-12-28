// The shelf's overlays: a card open full size (stacks with their files to pick from), the right-click and clear menus,
// the note being typed, and what every action does.
#include <cmath>

#include "anim.h"
#include "shelf_ui.h"
#include "shelf_provenance.h"
#include "shelf_link_preview.h"
#include "shelf_filter_layout.h"
#include "chrome.h"
#include "starfall.h"

namespace shelfui {

namespace {

using K = sys::ShelfKind;
constexpr float kMenuW = 206, kMenuRow = 27, kMenuRowMin = 21, kMenuPad = 6, kMenuSep = 9, kMenuCap = 24;
constexpr float kHeadH = 58, kBarH = 30, kBarGap = 8; // the preview's title row and its row of actions
constexpr float kPillPad = 14;
constexpr float kTile = 104, kDocTileH=112; // compact file tiles in the same preview
constexpr float kNoteBarH = 50;
constexpr int64_t kHourSecs = 3600, kDaySecs = 24 * 3600;
constexpr size_t kPreviewText = sys::Shelf::kOpenText;

constexpr size_t kWhereMax = 18; // a folder's name in a menu row, at most
constexpr int kSmallerFormat = sys::FileJob::kJpg;

struct Entry {
    std::wstring label;
    Action act;
    bool danger = false, gap = false; // gap: a hairline above it
    int arg = 0;
};

int64_t UnixNow() {
    FILETIME ft;
    GetSystemTimeAsFileTime(&ft);
    constexpr int64_t kUnixDiff = 11644473600LL;
    return (int64_t)(((uint64_t)ft.dwHighDateTime << 32 | ft.dwLowDateTime) / 10000000ULL) - kUnixDiff;
}

Color Solid(const Theme& t) { // an overlay's body: never see-through, whatever the look
    Color b = t.bg;
    b.a = 1;
    return b.Mix(Color{t.cardHi.r, t.cardHi.g, t.cardHi.b, 1}, 0.55f);
}

std::vector<size_t> Picked(const View& v) {
    std::vector<size_t> out;
    for (size_t i = 0; i < v.picks.size(); ++i)
        if (v.picks[i]) out.push_back(i);
    return out;
}

bool Loose(const sys::ShelfItem& it) { // has a real file to show or copy the path of
    return std::any_of(it.files.begin(), it.files.end(), [](const sys::ShelfFile& f) { return !f.owned; });
}

bool Ours(const sys::ShelfFile& f) { return f.owned || sys::Shelf::Own(f.path); } // only the shelf has it

std::wstring LongDetail(const sys::ShelfItem& it) { // the whole of a long text, not just the start the card has
    size_t n = (size_t)(it.textBytes / sizeof(wchar_t));
    return std::to_wstring(n) + L" characters" + (it.textCut ? L"  ·  Only the first 16 MB" : n > kPreviewText ? L"  ·  its start" : L"");
}

int MediaKind(const sys::ShelfItem& it) { // what every file of the card is, the same for all; kNoMedia when they differ
    using J = sys::FileJob;
    int kind = J::kNoMedia;
    for (const auto& f : it.files) {
        int m = f.dir ? J::kNoMedia : f.owned ? J::kPicture : J::MediaOf(f.path);
        if (m == J::kNoMedia || (kind != J::kNoMedia && m != kind)) return J::kNoMedia;
        kind = m;
    }
    return kind;
}

std::wstring Where(const std::wstring& front) { // " to Downloads", or "…" when there's no window to send to: a picker asks
    if (front.empty()) return L"…";
    std::wstring name = Folder(front + L"\\x");
    if (name.empty()) name = front;
    if (name.size() > kWhereMax) name = name.substr(0, kWhereMax - 1) + L"…";
    return L" to " + name;
}

std::vector<Entry> Entries(const Model& m, const sys::ShelfItem& it) {
    std::vector<Entry> e = {{L"Paste", kPaste},{L"Move to collection…",kMoveCollection}};
    if (m.shelf.CanPlain(it)) e.push_back({L"Paste as plain text", kPastePlain}); // files paste as their paths
    e.push_back({L"Copy", kCopy});
    size_t typed = e.size();
    if (it.kind == K::Link) {
        e.push_back({L"Open link", kOpen});
        if (m.shelf.CanReadCopiedPage(it.id)) e.push_back({L"Read copied details", kReadPage});
        if (sys::shelfkind::CleanLink(it.text) != it.text) e.push_back({L"Copy without tracking", kCopyClean});
    }
    if (it.kind == K::Color) e.insert(e.end(), {{L"Copy as HEX", kHex}, {L"Copy as RGB", kRgb}, {L"Copy as HSL", kHsl}});
    if (it.kind == K::Image) e.push_back({L"Save to Downloads", kSaveImages});
    if (it.HasFiles() && !it.Stack() && Loose(it)) e.push_back({L"Show in folder", kShowFolder});
    if (it.HasFiles() && Loose(it)) e.push_back({L"Copy path", kCopyPath});
    if (it.Stack()) e.push_back({L"Ungroup", kUngroup});
    if(std::any_of(it.files.begin(),it.files.end(),[](const auto& f){return f.Gone();}))e.push_back({L"Check missing files again",kRetryMissing});
    if (e.size() > typed) e[typed].gap = true;
    if (it.HasFiles()) { // the last step: where the files go, and as what
        size_t at = e.size();
        std::wstring where = Where(V().front);
        e.push_back({(where == L"…" ? L"Copy to" : L"Copy") + where, kSendCopy});
        if (Loose(it)) e.push_back({(where == L"…" ? L"Move to" : L"Move") + where, kSendMove});
        e.push_back({(where == L"…" ? L"Zip to" : L"Zip") + where, kSendZip});
        if (MediaKind(it) != sys::FileJob::kNoMedia) e.push_back({L"Convert to…", kConvertMenu});
        e[at].gap = true;
    }
    e.push_back({it.note.empty() ? L"Add note" : L"Edit note", kNote, false, true});
    e.push_back({it.pinned ? L"Unpin" : L"Pin", kPin});
    e.push_back({it.Stack()?L"Open stack":L"Preview", kPreview});
    e.push_back({L"Delete", kDelete, true, true});
    return e;
}

bool Pill(Ui& ui, const Theme& t, uint32_t id, const D2D1_RECT_F& r, const std::wstring& label, bool primary, bool live) {
    return sheet::Act(ui, t, id, r, label.c_str(), primary, false, live);
}

void Header(PageCtx& p, const D2D1_RECT_F& r, const sys::ShelfItem& it, bool live) {
    Ui& ui = p.ui;
    Canvas& c = ui.C();
    const Theme& t = p.shell;
    View& v = V();
    if (w::IconBtn(ui, t, Ui::Id("sh.pv.close"), {r.left + 22, r.top + 23}, 32, glyph::Close, 19, live)) v.preview = 0;
    float right = r.right - 12;
    uint32_t pin = Ui::Id("sh.pv.pin");
    D2D1_RECT_F pr = Rect(right - 32, r.top + 7, 32, 32);
    Ui::Hit h = live ? ui.Button(pin, pr) : Ui::Hit{};
    float lit = ui.Smooth(pin + 1, it.pinned ? 1.0f : 0, 14);
    c.Dot({pr.left + 16, pr.top + 16}, 15, t.accent.Alpha(0.2f * lit).Mix(t.text.Alpha(0.09f), h.hover ? 0.5f : 0));
    PinMark(c, {pr.left + 16, pr.top + 16}, 15, t.textDim.Mix(t.accentHi, lit));
    if (h.clicked) Do(p, it.id, kPin);
    D2D1_RECT_F title = {r.left + 46, r.top + 6, pr.left - 8, r.top + 26};
    c.Text(it.Name(), title, Weight::Medium, 14, t.text);
    std::wstring sub = (it.Long() ? LongDetail(it) : Detail(it)) + (it.count > 1 ? L"  ·  added " + std::to_wstring(it.count) + L" times" : L"");
    if(it.Stack()){
        const auto selected=Picked(v);
        if(!selected.empty()){
            uint64_t total=0;size_t known=0;
            for(size_t index:selected)if(index<it.files.size()){
                const auto& file=it.files[index];
                if(file.sizeKnown){total+=file.sizeBytes;++known;}
                else if(!file.owned && !file.dir)p.m.shelf.Look(it.id,index);
            }
            sub=std::to_wstring(selected.size())+L" selected of "+std::to_wstring(it.files.size());
            if(known){
                wchar_t amount[48]{};
                if(total>=1024ull*1024ull)swprintf_s(amount,L"%.1f MiB",static_cast<double>(total)/(1024.*1024.));
                else if(total>=1024)swprintf_s(amount,L"%.1f KiB",static_cast<double>(total)/1024.);
                else swprintf_s(amount,L"%llu B",static_cast<unsigned long long>(total));
                sub+=L"  ·  "+std::wstring(amount)+(known<selected.size()?L" known":L"");
            }
        }
    }
    c.Text(sub, {title.left, title.bottom, title.right, title.bottom + 16}, Weight::Light, 11, t.textDim);
    DrawSourceIcon(c,p.m,it.sourceApp,{title.left+6.f,title.bottom+24},12,t.textDim);
    c.Text(sys::shelfmeta::SourceDetail(it.sourceApp),{title.left+14,title.bottom+16,title.right,title.bottom+32},Weight::Regular,10.5f,t.textDim);
}

std::vector<std::pair<std::wstring, Action>> BarActions(const Model& m, const sys::ShelfItem& it, size_t picked) {
    std::vector<std::pair<std::wstring, Action>> a = picked ? std::vector<std::pair<std::wstring,Action>>{{L"Copy selected", kCopy},{L"Paste selected",kPaste}} : std::vector<std::pair<std::wstring,Action>>{{L"Paste",kPaste},{L"Copy",kCopy}};
    std::wstring n = picked ? L" " + std::to_wstring(picked) : L"";
    if (it.kind == K::Link) a.push_back({L"Open", kOpen});
    if (m.shelf.CanReadCopiedPage(it.id)) a.push_back({L"Read copied details", kReadPage});
    if (it.kind == K::Link && sys::shelfkind::CleanLink(it.text) != it.text) a.push_back({L"Copy clean", kCopyClean});
    if (it.kind == K::Image) a.push_back({L"Save" + n, kSaveImages});
    if (it.Stack() && picked) a.insert(a.end(), {{L"Split" + n, kSplitPicked}, {L"Remove" + n, kDropPicked}});
    if (it.Stack() && !picked) a.push_back({L"Ungroup",kUngroup});
    if (it.HasFiles() && !it.Stack() && Loose(it)) a.push_back({L"Show in folder", kShowFolder});
    if (it.HasFiles() && Loose(it)) a.push_back({L"Copy path", kCopyPath});
    a.push_back({it.note.empty() ? L"Add note" : L"Edit note", kNote});
    return a;
}

void Bar(PageCtx& p, const D2D1_RECT_F& r, const sys::ShelfItem& it, bool live) { // what doesn't fit is still in the right-click menu
    Ui& ui = p.ui;
    Canvas& c = ui.C();
    View& v = V();
    std::vector<size_t> picks = Picked(v);
    float x = r.left;
    int i = 0;
    for (const auto& [label, act] : BarActions(p.m, it, picks.size())) {
        float w = c.Measure(label, Weight::Medium, 12) + 2 * kPillPad;
        if (x + w > r.right) break;
        const bool activated=Pill(ui,p.shell,Ui::Id("sh.pv.act",i++),Rect(x,r.top,w,kBarH),label,act==kPaste,live);
        if(live)ui.Name(label);
        if(activated){Do(p,it.id,act,picks);return;}
        x += w + kBarGap;
    }
}

void Scrolled(PageCtx& p, const D2D1_RECT_F& body, const sys::ShelfItem& it, bool live) { // a text or code, the whole of it
    Ui& ui = p.ui;
    Canvas& c = ui.C();
    const Theme& t = p.shell;
    View& v = V();
    static float codeH = 0; // code measures itself as it draws: last frame's height scrolls this one
    bool code = it.kind == K::Code;
    const std::wstring* whole = p.m.shelf.OpenText(it.id); // a long one is read by the worker: its start until then
    const std::wstring& from = whole && !whole->empty() ? *whole : it.text;
    std::wstring start; // a whole one isn't copied every frame
    if (from.size() > kPreviewText) start = from.substr(0, kPreviewText);
    const std::wstring& s = start.empty() ? from : start;
    uint64_t key = it.id << 4 | 8;
    float h = code ? codeH : ParaHeight(s, Width(body), Weight::Regular, 13, key);
    float off = sheet::Scroll(ui, "sh.pv.scroll", v.pvScroll, body, h, live);
    c.PushClip(body);
    if (code) {
        c.Fill(body, 10, t.track.Alpha(0.35f));
        Code(c, t, s, {body.left + 10, body.top + 8 - off}, Width(body) - 20, key, codeH);
        codeH += 16;
    } else {
        Para(c, s, {body.left, body.top - off, body.right, body.top - off + 1e5f}, Weight::Regular, 13, t.text, key); // the same layout the height came from
    }
    c.PopClip();
    sheet::Fades(ui,t,"sh.pv.scroll",body,off,h);
}

void LinkView(PageCtx& p, const D2D1_RECT_F& b, const sys::ShelfItem& it) {
    Canvas& c = p.ui.C();
    const Theme& t = p.shell;
    sys::shelfkind::Link l = sys::shelfkind::ReadLink(it.text);
    D2D1_POINT_2F o = {b.left + 22, b.top + 22};
    LinkOriginBadge(c,t,o,44,l.origin);
    c.Text(l.site, Rect(b.left + 56, b.top + 4, Width(b) - 56, 22), Weight::Medium, 16, t.text);
    const bool copied = !it.copiedTitle.empty() || !it.copiedDescription.empty();
    c.Text(copied ? L"From copied HTML" : L"From address  ·  " + l.type, Rect(b.left + 56, b.top + 26, Width(b) - 56, 16), Weight::Light, 11.5f, t.textDim);
    uint64_t key = it.id << 4;
    // This is an offline label, not the page's verified HTML title.
    const auto& heading = it.copiedTitle.empty() ? it.copiedDescription : it.copiedTitle;
    Para(c, copied ? heading : l.title, Rect(b.left, b.top + 56, Width(b), 40), Weight::Regular, 15, t.text, key | 9);
    Para(c, it.text, Rect(b.left, b.top + 100, Width(b), 42), Weight::Light, 12, t.textDim, key | 10);
    std::wstring clean = sys::shelfkind::CleanLink(it.text);
    const float h=Height(b);
    const bool showClean=clean!=it.text && h>190;
    // Keep the existing tracking-free link visible in compact drawers.
    // In a taller drawer we have room for the status and both addresses.
    const bool statusRoom=h>170 && (!showClean || h>225);
    if (copied && !it.copiedTitle.empty() && !it.copiedDescription.empty() && h > 170) {
        Para(c, it.copiedDescription, Rect(b.left, b.top+148, Width(b), h-148), Weight::Regular, 12, t.textDim, key | 8);
    } else if (!copied && statusRoom) {
        const float statusH=(std::min)(34.f,h-148.f);
        Para(c, sys::linkpreview::OfflineStatus(it.text), Rect(b.left, b.top+148, Width(b), statusH), Weight::Regular, 11, t.textDim, key | 8);
    }
    if (showClean) {
        const float y=statusRoom?188.f:158.f;
        c.TextSp(L"WITHOUT TRACKING", Rect(b.left, b.top + y, Width(b), 12), Weight::Medium, 9.5f, t.textLow, 1.4f);
        Para(c, clean, Rect(b.left, b.top + y+16, Width(b), h-y-16), Weight::Light, 12, t.accentHi, key | 11);
    }
}

void ColorView(PageCtx& p, const D2D1_RECT_F& b, const sys::ShelfItem& it, bool live) {
    Ui& ui = p.ui;
    Canvas& c = ui.C();
    const Theme& t = p.shell;
    float side = (std::min)(Height(b), Width(b) * 0.42f);
    D2D1_RECT_F sw = Rect(b.left, b.top, side, side);
    c.Fill(sw, 18, Color::Rgb(it.rgb));
    c.Stroke(sw, 18, Color{1, 1, 1, 0.2f}, 1);
    float x = sw.right + 20, w = b.right - x;
    const Action acts[3] = {kHex, kRgb, kHsl};
    const wchar_t* names[3] = {L"HEX", L"RGB", L"HSL"};
    for (int i = 0; i < 3; ++i) {
        float y = b.top + 6 + i * 44;
        c.TextSp(names[i], Rect(x, y, 60, 12), Weight::Medium, 9.5f, t.textLow, 1.4f);
        c.Text(sys::shelfkind::ColorText(it.rgb, i), Rect(x, y + 14, w - 74, 22), Weight::Medium, 14, t.text);
        if (sheet::Act(ui, t, Ui::Id("sh.pv.col", i), Rect(b.right - 64, y + 8, 64, 26), L"Copy", false, false, live)) Do(p, it.id, acts[i]);
    }
}

void Single(PageCtx& p, const D2D1_RECT_F& b, const sys::ShelfItem& it) { // one picture big, or one file on glass
    Canvas& c = p.ui.C();
    const Theme& t = p.shell;
    const Art* big = Thumb(c, p.m, it.id, 0, true);
    const Art* little = big ? nullptr : Thumb(c, p.m, it.id, 0, false); // while the big one is made
    const Art* art = big ? big : little;
    if (it.kind == K::Image && art && !art->icon) {
        auto image=b;
        if(art->sourceW&&art->sourceH&&Height(b)>40){
            image.bottom-=18;
            const auto size=std::to_wstring(art->sourceW)+L" × "+std::to_wstring(art->sourceH)+L" px";
            c.Text(size,Rect(b.left,b.bottom-16,Width(b),16),Weight::Regular,11,t.textDim,Align::Right);
        }
        Cover(c,art->bmp.Get(),art->brush.Get(),image,0,1,true);
        return;
    }
    constexpr float kBigTile = 96;
    D2D1_RECT_F tile = Rect(b.left, b.top, kBigTile, kBigTile);
    FilePreview(c, tile, 12, art, KindGlyph(it), t);
    const sys::ShelfFile& f = it.files[0];
    float x = tile.right + 18;
    c.Text(f.name, Rect(x, b.top + 10, b.right - x, 22), Weight::Medium, 15, t.text);
    c.Text(f.dir ? L"Folder" : f.owned ? L"Image kept by the shelf, encrypted" : Ours(f) ? L"File kept by the shelf" : L"File", Rect(x, b.top + 34, b.right - x, 16), Weight::Light, 11.5f, t.textDim);
    if (!f.owned) Para(c, f.path, Rect(x, b.top + 56, b.right - x, Height(b) - 56), Weight::Light, 12, t.textDim, it.id << 4 | 12);
}

void StackView(PageCtx& p, const D2D1_RECT_F& b, const sys::ShelfItem& it, bool live) { // every file of a stack, to pick from or carry out
    Ui& ui = p.ui;
    Canvas& c = ui.C();
    const Theme& t = p.shell;
    View& v = V();
    if (v.picks.size() != it.files.size()) v.picks.assign(it.files.size(), false);
    const bool grid=it.kind==K::Image;
    const int cols=grid?(std::max)(2,(int)((Width(b)+kGap)/(kTile+kGap))):
        cove::ShelfDocumentColumns(Width(b));
    const int rows=((int)it.files.size()+cols-1)/cols;
    const float wide=(Width(b)-(cols-1)*kGap)/cols;
    const float ch=grid?(std::min)(wide,kTile):kDocTileH;
    const float content=rows*(ch+kGap)-kGap;
    const float cw=(std::max)(1.f,wide-(content>Height(b)?14.f/cols:0.f));
    float off = sheet::Scroll(ui, "sh.pv.scroll", v.pvScroll, b, content, live && !v.carry);
    D2D1_POINT_2F ms = ui.In().mouse, ps = ui.In().pressPos;
    c.PushClip(b);
    for (size_t i = 0; i < it.files.size(); ++i) {
        D2D1_RECT_F r = Rect(b.left + (i % cols) * (cw + kGap), b.top - off + (i / cols) * (ch + kGap), cw, ch);
        if (r.bottom < b.top || r.top > b.bottom) continue;
        uint32_t id = Ui::Id("sh.pv.file", (int)i);
        Ui::Hit h = live && !v.carry ? ui.Button(id, {r.left, (std::max)(r.top, b.top), r.right, (std::min)(r.bottom, b.bottom)}) : Ui::Hit{};
        if (ui.IsActive(id) && ui.In().down && !v.carried && std::hypot(ms.x - ps.x, ms.y - ps.y) > kDragStart) {
            v.carry = it.id; // a file carried out of the stack: off the list it splits, out of the panel it drops anywhere
            v.carrySlot = (int)i;
            v.carried = true;
        }
        bool picked = v.picks[i];
        if(live&&!v.carry){ui.Name(it.files[i].name,picked?L"Selected":L"Not selected");ui.Mark(Ui::Role::Toggle,picked);}
        float lit = ui.Smooth(id + 1, picked ? 1.0f : 0, 16), hover = ui.Smooth(id + 2, h.hover ? 1.0f : 0, 16);
        const Art* a = i < sys::Shelf::kThumbSlots ? Thumb(c, p.m, it.id, i, false) : nullptr; // a long stack: the first ones, the rest by icon and name
        if (grid) {
            if (a) Cover(c, a->bmp.Get(), a->brush.Get(), r, 0, v.carrySlot == (int)i ? 0.4f : 1, true);
            else c.Fill(r, 12, t.track);
            if (i >= sys::Shelf::kThumbSlots) {
                c.Icon(glyph::Image, {(r.left + r.right) / 2, (r.top + r.bottom) / 2 - 8}, 24, t.textDim);
                c.Text(it.files[i].name, {r.left + 8, r.bottom - 26, r.right - 8, r.bottom - 8}, Weight::Regular, 10.5f, t.textDim, Align::Center);
            }
            if (hover > 0.01f) c.Fill(r, 12, Color{1, 1, 1, 0.08f * hover});
            c.Stroke(Inset(r, 1, 1), 11, t.accent.Alpha(lit), 2.5f);
        } else {
            c.Fill(r,12,t.cardHi.Mix(t.track,.45f*hover).Mix(t.accent.Alpha(.25f),.40f*lit));
            c.Stroke(Inset(r,1,1),11,picked?t.accentHi:t.hairTop,1.f+lit);
            const float tile=(std::max)(1.f,(std::min)(54.f,Width(r)-26.f));
            const auto ic=Rect(r.left+(Width(r)-tile)*.5f,r.top+9,tile,tile);
            FilePreview(c,ic,8,a,it.files[i].dir?glyph::Folder:glyph::File,t);
            const auto& name=it.files[i].name;
            if(c.Measure(name,Weight::Medium,11.5f)<=Width(r)-14.f){
                c.Text(name,Rect(r.left+7,r.top+68,Width(r)-14,18),Weight::Medium,11.5f,t.text,Align::Center);
                c.Text(Ours(it.files[i])?L"Kept by Shelf":Folder(it.files[i].path),
                    Rect(r.left+7,r.top+87,Width(r)-14,16),Weight::Regular,10.5f,t.textDim,Align::Center);
            }else{
                const uint64_t nameKey=0x8000000000000000ull|(it.id<<12)|static_cast<uint64_t>(i);
                Para(c,name,Rect(r.left+7,r.top+68,Width(r)-14,36),Weight::Medium,11.5f,t.text,nameKey);
            }
        }
        D2D1_POINT_2F dot={r.right-15,r.top+15};
        if(picked||hover>.01f||ui.Focused()==id){ // a pick mark: filled when picked
            c.Dot(dot, 9, picked ? t.accent : grid ? Color{0, 0, 0, 0.4f} : t.track);
            c.Ring(dot, 9, picked ? t.accent : Color{1, 1, 1, grid ? 0.8f : 0.25f}, 1.5f);
            if (picked) c.Icon(glyph::Check, dot, 13, t.onAccent, true);
        }
        if (h.clicked && !v.carried) v.picks[i] = !v.picks[i];
    }
    c.PopClip();
    sheet::Fades(ui,t,"sh.pv.scroll",b,off,content);
    if (v.carrySlot < 0 || v.carry != it.id) return;
    std::vector<size_t> picks = v.picks[(size_t)v.carrySlot] ? Picked(v) : std::vector<size_t>{(size_t)v.carrySlot}; // the picked ones go together
    if (ui.In().released) {
        if (!Inside(b, ui.In().mouse) && Inside(p.area, ui.In().mouse)) Do(p, it.id, kSplitPicked, picks); // dropped beside the list: their own cards
        v.carry = 0;
        v.carrySlot = -1;
    } else if (ui.In().down && !Inside(Inset(p.area, -8, -8), ui.In().mouse)) {
        p.m.shelfDrag = it.id; // out of the panel: the shell's drag takes them
        p.m.shelfPicks = picks;
        v.carry = 0;
        v.carrySlot = -1;
    }
}

}

void Do(PageCtx& p, uint64_t id, Action a, const std::vector<size_t>& picks, int arg) {
    Model& m = p.m;
    View& v = V();
    double now = p.ui.Now();
    const sys::ShelfItem* it = m.shelf.Find(id);
    if (!it && (a < kClearHour || a >= kSendCopy)) return;
    if (a >= kSendCopy && a != kConvertMenu && m.fileJob.Busy()) return Toast(v, now, L"One at a time: the last one is still going");
    auto send = [&](int kind, int format, UINT side) { // after the frame: a folder picker may have to ask first
        m.shelfSend = {id, kind, format, side, kind == sys::FileJob::kConvert ? std::wstring() : v.front, picks};
        v.preview = 0;
    };
    using S = sys::Shelf;
    auto copy = [&](S::CopyHow how, const wchar_t* done) {
        if (!m.shelf.Copy(id, how, picks)) return Toast(v, now, L"Couldn't copy that");
        v.copiedId = id;
        v.copiedAt = now;
        Toast(v, now, done);
    };
    switch (a) {
    case kPaste:
    case kPastePlain: // after the frame: the drawer hands the keyboard back to the app first
        m.shelfPaste = id;
        m.shelfPasteHow = a == kPaste ? S::kCopy : S::kPlain;
        m.shelfPicks = picks;
        v.preview = 0;
        break;
    case kCopy: copy(S::kCopy, L"Copied"); break;
    case kCopyClean: copy(S::kClean, L"Copied without tracking"); break;
    case kHex: copy(S::kHex, L"Copied as HEX"); break;
    case kRgb: copy(S::kRgb, L"Copied as RGB"); break;
    case kHsl: copy(S::kHsl, L"Copied as HSL"); break;
    case kCopyPath: copy(S::kPath, picks.size() > 1 || (picks.empty() && it->Stack()) ? L"Paths copied" : L"Path copied"); break;
    case kNote:
        if (m.shelfField == Model::kShelfNote) m.CommitShelfNote();
        m.shelfField = Model::kShelfNote;
        m.shelfNoteFor = id;
        m.shelfEdit = it->note;
        break;
    case kMoveCollection:
        v.libraryPanel=2;v.moveCard=id;v.libraryScroll=0;v.preview=0;v.moveError=false;v.confirmCollection=0;
        p.ui.Snap(Ui::Id("sh.lib.scroll"),0.f);p.ui.Unfocus();
        break;
    case kPin:
        Toast(v, now, it->pinned ? L"Unpinned" : L"Pinned to the top");
        m.shelf.Pin(id, !it->pinned);
        break;
    case kPreview:
        v.preview = id;
        v.picks.assign(it->files.size(), false);
        v.pvScroll = 0;
        break;
    case kDelete:
        if (v.preview == id) v.preview = 0;
        m.shelf.Remove(id);
        break;
    case kReadPage:
        m.shelf.RequestCopiedPage(id);
        break;
    case kOpen:
        if (m.shelf.OpenLink(id)) p.wantClose = true;
        break;
    case kShowFolder:
        if(m.shelf.ShowInFolder(id, picks.empty() ? 0 : picks[0]))p.wantClose=true;
        else Toast(v, now, L"File unavailable; check its original location");
        break;
    case kSaveImages: {
        int n = m.shelf.SaveImages(id, picks);
        Toast(v, now, n == 0 ? L"Nothing saved" : n == 1 ? L"Saved to Downloads" : L"Saved " + std::to_wstring(n) + L" to Downloads");
        break;
    }
    case kRetryMissing:
        m.shelf.RetryMissing(id);
        Toast(v,now,L"Checking original locations");
        break;
    case kUngroup:
        m.shelf.Split(id, {});
        if(v.preview==id){v.preview=0;v.picks.clear();}
        Forget();
        Toast(v, now, L"Ungrouped");
        break;
    case kSplitPicked:
        m.shelf.Split(id, picks);
        v.picks.assign(m.shelf.Find(id) ? m.shelf.Find(id)->files.size() : 0, false);
        if (!m.shelf.Find(id)) v.preview = 0;
        Forget(); // the rest moved up: their previews are asked for again
        Toast(v, now, L"Split off");
        break;
    case kDropPicked:
        m.shelf.DropFiles(id, picks);
        v.picks.assign(m.shelf.Find(id) ? m.shelf.Find(id)->files.size() : 0, false);
        Forget();
        break;
    case kSendCopy: send(sys::FileJob::kCopy, 0, 0); break;
    case kSendMove: send(sys::FileJob::kMove, 0, 0); break;
    case kSendZip: send(sys::FileJob::kZip, 0, 0); break;
    case kConvertMenu: // the same menu, now the formats
        v.menu = id;
        v.convMenu = true;
        v.menuSince = now;
        break;
    case kConvertTo: send(sys::FileJob::kConvert, arg % kSmaller, arg < kSmaller ? 0 : arg % kSmaller == sys::FileJob::kMp4 ? kSmallerVideo : kSmallerSide); break;
    case kClearHour:
    case kClearDay:
    case kClearAll: { // the filter and search say what; saved cards always stay
        int64_t from = a == kClearAll ? INT64_MIN : UnixNow() - (a == kClearHour ? kHourSecs : kDaySecs);
        int filter = v.filter;
        std::wstring query = m.shelfQuery;
        size_t n = m.shelf.ClearWhere([&](const sys::ShelfItem& x) { return x.at >= from && MatchesScope(x,v) && Matches(x, filter, query); });
        if (!n) Toast(v, now, L"Nothing to clear"); // else the undo pill says how many
        break;
    }
    }
}

void Menu(PageCtx& p, const D2D1_RECT_F& area) {
    Ui& ui = p.ui;
    Canvas& c = ui.C();
    const Theme& t = p.shell;
    View& v = V();
    const sys::ShelfItem* it = v.menu ? p.m.shelf.Find(v.menu) : nullptr;
    std::vector<Entry> list;
    std::wstring cap;
    if (v.clearMenu) {
        static const wchar_t* const kNames[] = {L"everything", L"text", L"links", L"images", L"files", L"colours", L"code"};
        list = {{L"Last hour", kClearHour}, {L"Last 24 hours", kClearDay}, {L"Everything", kClearAll, true}};
        cap = std::wstring(L"Clears ") + kNames[(std::clamp)(v.filter, 0, 6)] + (p.m.shelfQuery.empty() ? L"" : L" found");
    } else if (it && v.convMenu) { // what fits this kind of file, and only what windows can write here
        using J = sys::FileJob;
        int media = MediaKind(*it);
        for (int f = 0; f < J::kFormats; ++f) {
            if (!J::Fits(media, f) || !J::CanMake(f)) continue;
            if (std::all_of(it->files.begin(), it->files.end(), [&](const sys::ShelfFile& sf) { return !sf.owned && J::FormatOf(sf.path) == f; })) continue; // already that: nothing to make
            std::wstring name = J::FormatName(f);
            if (media == J::kVideo && f >= J::kMp3) name += L", sound only";
            if (media == J::kVideo && f == J::kGif) name += L", first minute";
            list.push_back({name, kConvertTo, false, media == J::kVideo && f == J::kMp3, f});
        }
        if (media == J::kPicture && J::CanMake(kSmallerFormat))
            list.push_back({L"Smaller JPG, " + std::to_wstring(kSmallerSide) + L" px", kConvertTo, false, true, kSmaller + kSmallerFormat});
        if (media == J::kVideo && J::CanMake(J::kMp4)) list.push_back({L"Smaller MP4, 720p", kConvertTo, false, true, kSmaller + J::kMp4});
        bool ours = std::any_of(it->files.begin(), it->files.end(), Ours), all = std::all_of(it->files.begin(), it->files.end(), Ours); // nothing lands beside the shelf's own copies
        cap = media == J::kDocument ? L"Every page, at 300 dpi"
              : media == J::kPicture && it->Stack() && J::CanMake(J::kPdf) ? (all ? L"Into Downloads; PDF makes one" : ours ? L"Beside them, or Downloads" : L"Beside the originals; PDF makes one")
              : all ? L"Saved to Downloads"
              : ours ? L"Beside the originals, or Downloads"
                     : L"Saved beside the originals";
    } else if (it) {
        list = Entries(p.m, *it);
    } else {
        v.menu = 0;
        return;
    }
    float head = 2 * kMenuPad + (cap.empty() ? 0 : kMenuCap + 6);
    auto run = [&](size_t a, size_t b, float row) { // one column's rows; a hairline never starts a column
        float s = 0;
        for (size_t i = a; i < b; ++i) s += row + (list[i].gap && i != a ? kMenuSep : 0);
        return s;
    };
    size_t n = list.size(), split = n; // past split: the second column
    float room = Height(area), row = kMenuRow;
    float h = head + run(0, n, row);
    if (h > room && Width(area) >= 2 * kMenuW) { // too tall for the panel: side by side, split at the hairline nearest the middle
        float best = h;
        for (size_t i = 1; i < n; ++i)
            if (list[i].gap && (std::max)(run(0, i, row), run(i, n, row)) + head < best) best = (std::max)(run(0, i, row), run(i, n, row)) + head, split = i;
        h = best;
    }
    if (h > room) { // still too tall: the rows close up, never under kMenuRowMin
        float rows = (float)(std::max)(split, n - split), seps = (std::max)(run(0, split, 0), split < n ? run(split, n, 0) : 0);
        row = (std::max)(kMenuRowMin, (room - head - seps) / (std::max)(rows, 1.0f));
        h = head + (std::max)(run(0, split, row), split < n ? run(split, n, row) : 0);
    }
    float bw = split < n ? 2 * kMenuW : kMenuW;
    float x = v.clearMenu ? v.menuAt.x - bw : v.menuAt.x, y = v.menuAt.y;
    x = (std::clamp)(x, area.left, (std::max)(area.left, area.right - bw));
    if (y + h > area.bottom) y = (std::max)(area.top, v.clearMenu || v.menuAt.y - h < area.top ? area.bottom - h : v.menuAt.y - h); // no room below: upward, or bottom aligned
    float k = ui.SmoothFrom(Ui::Id("sh.menu.in", (int)(v.menu ^ (v.clearMenu ? 0x5A5A : 0))), 1, 0, w::kPopFade);
    D2D1_RECT_F box = Rect(x, y + (1 - k) * 6, bw, h);
    w::Pop(c, t, box, w::kPopRadius, k);
    float top = box.top + kMenuPad, ry = top;
    if (!cap.empty()) {
        c.Text(cap, Rect(box.left + 14, ry, kMenuW - 28, kMenuCap - 4), Weight::Light, 11, t.textDim);
        if (v.clearMenu) c.Text(L"Saved cards stay", Rect(box.left + 14, ry + 13, kMenuW - 28, 12), Weight::Light, 9.5f, t.textLow);
        ry += kMenuCap + 6;
        top = ry;
    }
    if (split < n) c.Line({box.left + kMenuW, box.top + 10}, {box.left + kMenuW, box.bottom - 10}, t.line, 1, false);
    int i = 0;
    for (const Entry& e : list) {
        bool second = (size_t)i >= split;
        float left = box.left + (second ? kMenuW : 0);
        if ((size_t)i == split) ry = top;
        else if (e.gap) {
            c.Line({left + 12, ry + kMenuSep / 2}, {left + kMenuW - 12, ry + kMenuSep / 2}, t.line, 1, false);
            ry += kMenuSep;
        }
        D2D1_RECT_F rowR = Rect(left + 5, ry, kMenuW - 10, row);
        uint32_t id = Ui::Id("sh.menu.row", i++);
        Ui::Hit hit = ui.Button(id, rowR);
        float hv = w::RowHover(ui, id, hit.hover);
        if (hv > 0.01f) c.Fill(rowR, w::kRowRadius, (e.danger ? sheet::kDanger.Alpha(0.22f) : t.track).Alpha(hv));
        c.Text(e.label, Inset(rowR, 10, 0), Weight::Regular, 12, e.danger ? sheet::kDanger : t.text);
        if (hit.clicked) {
            uint64_t target = v.menu;
            v.menu = 0;
            v.clearMenu = v.convMenu = false;
            Do(p, target, e.act, {}, e.arg);
            return;
        }
        ry += row;
    }
    bool away = (ui.In().pressed || ui.RClick(area)) && !Inside(box, ui.In().mouse);
    if (away && ui.Now() != v.menuSince) { // a click anywhere else closes it
        v.menu = 0;
        v.clearMenu = v.convMenu = false;
    }
}

void NoteBar(PageCtx& p, const D2D1_RECT_F& area) {
    Ui& ui = p.ui;
    Canvas& c = ui.C();
    const Theme& t = p.shell;
    Model& m = p.m;
    const sys::ShelfItem* it = m.shelfNoteFor ? m.shelf.Find(m.shelfNoteFor) : nullptr;
    if (m.shelfNoteFor && !it) {
        m.shelfField = Model::kShelfNone;
        return;
    }
    D2D1_RECT_F bar = Rect(area.left, area.bottom - kNoteBarH, Width(area), kNoteBarH);
    c.Fill(Rect(bar.left, bar.top - 4, Width(bar), kNoteBarH + 4), 18, Color{0, 0, 0, 0.18f});
    c.Fill(bar, 18, Solid(t));
    c.Stroke(bar, 18, t.accent.Alpha(0.7f), 1.5f);
    c.Icon(glyph::Edit, {bar.left + 22, (bar.top + bar.bottom) / 2}, 17, t.accentHi);
    constexpr float kSaveW = 64;
    D2D1_RECT_F text = {bar.left + 42, bar.top, bar.right - kSaveW - 70, bar.bottom};
    float w = m.shelfEdit.empty() ? 0 : c.TextOnce(m.shelfEdit, text, Weight::Regular, 12.5f, t.text);
    if (m.shelfEdit.empty()) c.Text(it ? L"A note for " + it->Name() : m.shelf.Keep() ? L"New note" : L"Note for this session", text, Weight::Regular, 12.5f, t.textDim);
    if (std::fmod(ui.Now(), 1.0) < 0.55) c.Line({text.left + w + 1.5f, bar.top + 15}, {text.left + w + 1.5f, bar.bottom - 15}, t.text, 1.5f); // caret
    ui.KeepAlive();
    std::wstring left = std::to_wstring(sys::Shelf::kNoteMax - (std::min)(m.shelfEdit.size(), sys::Shelf::kNoteMax));
    c.Text(left, Rect(text.right + 4, bar.top, 43, kNoteBarH), Weight::Regular, 11, t.textDim, Align::Right);
    if (sheet::Act(ui, t, Ui::Id("sh.note.save"), Rect(bar.right - kSaveW - 10, bar.top + 10, kSaveW, kNoteBarH - 20), L"Save", true, false, true)) {
        m.CommitShelfNote();
        return;
    }
    if (ui.In().pressed && !Inside(bar, ui.In().mouse)) m.CommitShelfNote(); // clicked away: kept, like the city field
}

void Preview(PageCtx& p, const D2D1_RECT_F& area, bool live) {
    Ui& ui = p.ui;
    Canvas& c = ui.C();
    const Theme& t = p.shell;
    View& v = V();
    const sys::ShelfItem* it = p.m.shelf.Find(v.preview);
    if (!it) return;
    float k = ui.SmoothFrom(Ui::Id("sh.pv.in", (int)it->id), 1, 0, 18);
    D2D1_RECT_F r = {area.left, area.top + (1 - k) * 14, area.right, area.bottom + (1 - k) * 14};
    c.Fill(r, 20, Solid(t));
    c.StrokeV(r, 20, t.hairTop, t.hairBot, 1);
    Header(p, Rect(r.left, r.top, Width(r), kHeadH), *it, live);
    if (!v.preview) return; // closed by its own button
    D2D1_RECT_F body = {r.left + 16, r.top + kHeadH + 8, r.right - 16, r.bottom - kBarH - 24};
    if (it->Stack()) StackView(p, body, *it, live);
    else if (it->HasFiles()) Single(p, body, *it);
    else if (it->kind == K::Link) LinkView(p, body, *it);
    else if (it->kind == K::Color) ColorView(p, body, *it, live);
    else Scrolled(p, body, *it, live);
    it = p.m.shelf.Find(v.preview); // again: a split moves the cards in memory
    if (!it) return; // split or removed from inside
    if (!it->note.empty()) c.Text(L"“" + it->note + L"”", Rect(r.left + 16, r.bottom - kBarH - 22, Width(r) - 32, 16), Weight::Light, 11, t.accentHi);
    Bar(p, Rect(r.left + 16, r.bottom - kBarH - 10, Width(r) - 32, kBarH), *it, live);
    if (live && ui.RClick(r)) v.preview = 0; // right click closes, like the sheets
}

}
