// The shelf's cards: their faces per kind, the previews and text layouts they draw from, made once and let go when unused.
#include <cmath>
#include <unordered_map>
#include <unordered_set>

#include "shelf_ui.h"
#include "shelf_provenance.h"


namespace shelfui {

namespace {

constexpr size_t kArtMax = sys::shelfthumb::DeviceEntries; // previews held on the device at most; the oldest unused go first
constexpr uint32_t kIdleFrames = 900; // a preview not drawn this many frames is let go
constexpr uint32_t kSweepEvery = 120;
constexpr size_t kCardText = 420; // a card shows the start of a text, never lays out all of it
constexpr size_t kScanMax = 64 * 1024; // search reads this much of a text
constexpr float kFootH = 14;
constexpr size_t kSigChars = 32; // a text's first and last this many characters go into its signature
constexpr float kGoneVeil = 0.6f; // how far the picture of a file that isn't there sinks into its card
const Color kWhite{1, 1, 1, 1};

std::unordered_map<uint64_t, Art> arts; // previews on the current device, by thumb key
std::unordered_set<uint64_t> lost; // keys whose file wasn't there when last drawn: tried again once it's back
ID2D1RenderTarget* artTarget = nullptr;
struct OwnerArt {ComPtr<ID2D1Bitmap> bitmap;std::shared_ptr<const std::vector<uint32_t>> pixels;};
std::unordered_map<std::wstring,OwnerArt> ownerArt; // device cache; bounded by source cache
ID2D1RenderTarget* ownerTarget=nullptr;
bool forgot = false;
uint32_t frame = 0;
uint64_t accessSerial=0;

struct Lay {
    ComPtr<IDWriteTextLayout> layout;
    float w = 0, h = 0;
    uint64_t hash = 0;
    uint32_t used = 0;
};
std::unordered_map<uint64_t, Lay> lays; // wrapped text by key: a card's start of text, the open preview's whole
ComPtr<ID2D1SolidColorBrush> ink; // for the layouts drawn here
ComPtr<ID2D1SolidColorBrush> roles[sys::shelfkind::kPunct + 1]; // code colours, set each frame from the theme
std::wstring monoFamily; // a fixed-width face from the system's own fonts, found once
bool monoLooked = false;

uint64_t TextHash(const std::wstring& s) {
    uint64_t h = 1469598103934665603ULL ^ s.size();
    for (wchar_t ch : s) h = (h ^ ch) * 1099511628211ULL;
    return h;
}

IDWriteTextFormat* Mono(float size) {
    static std::unordered_map<int, ComPtr<IDWriteTextFormat>> fmts;
    if (!monoLooked) { // the first fixed-width family, one with mono in its name preferred
        monoLooked = true;
        ComPtr<IDWriteFontCollection> fonts;
        if (SUCCEEDED(gfx::DWrite()->GetSystemFontCollection(&fonts))) {
            std::wstring any;
            for (UINT32 i = 0; i < fonts->GetFontFamilyCount() && monoFamily.empty(); ++i) {
                ComPtr<IDWriteFontFamily> fam;
                ComPtr<IDWriteFont> font;
                ComPtr<IDWriteFont1> f1;
                ComPtr<IDWriteLocalizedStrings> names;
                if (FAILED(fonts->GetFontFamily(i, &fam)) || FAILED(fam->GetFirstMatchingFont(DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STRETCH_NORMAL, DWRITE_FONT_STYLE_NORMAL, &font)) ||
                    FAILED(font.As(&f1)) || !f1->IsMonospacedFont() || font->IsSymbolFont() || FAILED(fam->GetFamilyNames(&names)))
                    continue;
                wchar_t name[128] = {};
                names->GetString(0, name, 128);
                if (wcsstr(name, L"Mono")) monoFamily = name;
                else if (any.empty()) any = name;
            }
            if (monoFamily.empty()) monoFamily = any;
        }
    }
    int key = (int)std::lround(size * 10);
    auto it = fmts.find(key);
    if (it != fmts.end()) return it->second.Get();
    ComPtr<IDWriteTextFormat> f;
    if (monoFamily.empty() || FAILED(gfx::DWrite()->CreateTextFormat(monoFamily.c_str(), nullptr, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL,
                                                                      DWRITE_FONT_STRETCH_NORMAL, size, L"en-us", &f)))
        return gfx::TextFmt(Weight::Regular, size, Align::Left); // no fixed-width face: the usual one
    fmts[key] = f;
    return f.Get();
}

IDWriteTextLayout* Layout(const std::wstring& s, float w, float h, Weight wt, float size, uint64_t key, bool mono) {
    uint64_t hash = TextHash(s) ^ (uint64_t)(size * 100) << 48 ^ (uint64_t)wt << 40 ^ (mono ? 1ull << 63 : 0);
    Lay& l = lays[key];
    l.used = frame;
    if (l.layout && l.hash == hash && std::fabs(l.w - w) < 0.5f && std::fabs(l.h - h) < 0.5f) return l.layout.Get();
    IDWriteTextFormat* f = mono ? Mono(size) : gfx::TextFmt(wt, size, Align::Left);
    l.layout.Reset();
    if (!f || FAILED(gfx::DWrite()->CreateTextLayout(s.c_str(), (UINT32)s.size(), f, w, h, &l.layout))) return nullptr;
    l.layout->SetWordWrapping(DWRITE_WORD_WRAPPING_WRAP); // the shared format is one line; this layout alone wraps
    l.layout->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_NEAR);
    l.w = w, l.h = h, l.hash = hash;
    return l.layout.Get();
}

ID2D1SolidColorBrush* Ink(Canvas& c, Color col) {
    if (!ink) c.Target()->CreateSolidColorBrush(col.D2D(), &ink);
    if (ink) ink->SetColor(col.D2D());
    return ink.Get();
}

struct Facts { // what a card reads out of its text, worked out once per change: a long copy was scanned up to 64k characters every frame
    uint64_t sig = 0;
    std::wstring detail, head;
    sys::shelfkind::Link link;
};
std::unordered_map<uint64_t, Facts> facts; // by card id
constexpr size_t kFactsMax = 512; // past this the lot is dropped and refilled from what's in view

uint64_t Sig(const sys::ShelfItem& it) { // everything those facts come from, cheaply: kind, sizes, the text's ends, the files
    uint64_t h = 1469598103934665603ULL;
    auto mix = [&h](uint64_t v) { h = (h ^ v) * 1099511628211ULL; };
    mix((uint64_t)it.kind);
    mix(it.rgb);
    mix(it.text.size());
    mix(it.textBytes);
    mix((uint64_t)(uintptr_t)it.text.data()); // moved or replaced: a new buffer
    const size_t sigMax=it.kind==sys::ShelfKind::Link?sys::shelfmeta::kOriginUrlMax:kSigChars;
    for (size_t i = 0; i < it.text.size() && i < sigMax; ++i) mix(it.text[i]);
    for (size_t i = it.text.size() > kSigChars ? it.text.size() - kSigChars : it.text.size(); i < it.text.size(); ++i) mix(it.text[i]);
    mix(it.files.size());
    for (const sys::ShelfFile& f : it.files) {
        mix(f.path.size());
        mix(f.sizeKnown?f.sizeBytes:0);
        mix(f.sizeKnown?1:0);
        mix((f.dir ? 1u : 0u) | (f.owned ? 2u : 0u));
    }
    return h;
}

std::wstring Head(const std::wstring& s) { // the start of a text, blank lines folded: a card has room for a few lines
    std::wstring out;
    size_t a = s.find_first_not_of(L" \t\r\n");
    for (size_t i = a == std::wstring::npos ? s.size() : a; i < s.size() && out.size() < kCardText; ++i) {
        if (s[i] == L'\r') continue;
        if (s[i] == L'\n' && !out.empty() && out.back() == L'\n') continue;
        out += s[i] == L'\t' ? L' ' : s[i];
    }
    return out;
}

void Foot(Canvas& c, const D2D1_RECT_F& in, int glyph, const wchar_t* mark, const std::wstring& text, Color col) {
    float y = in.bottom - kFootH;
    if (glyph) c.Icon(glyph, {in.left + 6, y + kFootH / 2}, 12, col);
    else c.Text(mark, Rect(in.left, y, 22, kFootH), Weight::Medium, 9.5f, col);
    c.Text(text, Rect(in.left + (glyph ? 16 : 22), y, Width(in) - (glyph ? 16 : 22), kFootH), Weight::Light, 10.5f, col);
}

void Badges(Canvas& c, const Theme& t, const D2D1_RECT_F& r, const sys::ShelfItem& it, float hover, bool overArt,bool countInFooter) {
    if (it.pinned) {
        D2D1_POINT_2F o = {r.left + 14, r.top + 14};
        c.Dot(o, 10, overArt ? Color{0, 0, 0, 0.45f} : t.accent.Alpha(0.18f));
        PinMark(c, o, 12, overArt ? kWhite : t.accentHi);
    }
    if (it.count > 1&&!countInFooter) { // added again: a count instead of a copy
        std::wstring n = L"×" + std::to_wstring(it.count);
        float w = c.Measure(n, Weight::Medium, 10) + 12, x = r.right - 8 - w - 24 * hover; // steps aside for the x
        D2D1_RECT_F chip = Rect(x, r.top + 7, w, 16);
        c.Fill(chip, 8, overArt ? Color{0, 0, 0, 0.45f} : t.track);
        c.Text(n, chip, Weight::Medium, 10, overArt ? kWhite : t.textDim, Align::Center);
    }
}

const Art* ThumbOf(Canvas& c, Model& m, const sys::ShelfItem& it, size_t slot, bool big) {
    if (c.Target() != artTarget) Forget(), artTarget = c.Target(); // another device: nothing made for the old one is any use
    if (forgot) {
        forgot = false;
        m.shelf.ForgetThumbs(); // asked again, for this device
    }
    if (slot >= it.files.size()) return nullptr;
    if (sys::Shelf::Stale(it.files[slot])) m.shelf.Look(it.id, slot); // in view: is it still there
    uint64_t key = sys::Shelf::ThumbKey(it.id, slot, big);
    auto at = arts.find(key);
    if (it.files[slot].Gone()) {
        lost.insert(key);
        if (at == arts.end()) return nullptr;
    } else if (lost.erase(key) && (at == arts.end() || !at->second.bmp)) { // back: the try that failed doesn't count
        m.shelf.ForgetThumb(key);
        if (at != arts.end()) arts.erase(at), at = arts.end();
    }
    if (at != arts.end()) {
        at->second.used = frame;
        at->second.access=++accessSerial;
        return at->second.bmp ? &at->second : nullptr;
    }
    sys::Shelf::Pixels px;
    if (!m.shelf.TakeThumb(key, px)) {
        m.shelf.WantThumb(key); // made on the worker, posted when ready
        return nullptr;
    }
    const size_t bytes=sys::shelfthumb::Bytes(px.w,px.h);
    const bool valid=bytes&&px.px.size()==bytes/4;
    sys::shelfthumb::Reserve(arts,valid?bytes:0,[&](uint64_t old){m.shelf.ForgetThumb(old);lost.erase(old);});
    Art& a = arts[key];
    a.used = frame;a.access=++accessSerial;
    a.icon = px.icon;a.sourceW=px.sourceW;a.sourceH=px.sourceH;
    if (!valid) return nullptr; // none to be had: the card keeps its glyph, nothing asks again
    D2D1_BITMAP_PROPERTIES bp = D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
    ID2D1RenderTarget* rt = c.Target();
    if (FAILED(rt->CreateBitmap(D2D1::SizeU(px.w, px.h), px.px.data(), px.w * 4, bp, &a.bmp))) return nullptr;
    a.bytes=bytes;
    rt->CreateBitmapBrush(a.bmp.Get(), &a.brush);
    if(a.brush)a.brush->SetInterpolationMode(D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
    return a.brush ? &a : nullptr;
}

const wchar_t* Missing(Model& m, const sys::ShelfItem& it) { // what to say when nothing of a card is where it was; null: something is, or nobody knows yet
    bool away = false;
    for (size_t i = 0; i < it.files.size(); ++i) {
        if (it.files[i].Gone()) {
            away = away || it.files[i].where == sys::ShelfFile::kAway;
            continue;
        }
        for (size_t k = i; i > 0 && k < it.files.size() && it.files.size() <= sys::Shelf::kLooksMax; ++k) // the ones shown are gone: are the others of the stack
            if (it.files[k].where == sys::ShelfFile::kUnsure && sys::Shelf::Stale(it.files[k])) m.shelf.Look(it.id, k);
        return nullptr;
    }
    return it.files.empty() ? nullptr : away ? L"Drive not connected" : L"Moved or deleted";
}

}

View& V() {
    static View v;
    return v;
}

const Art* Thumb(Canvas& c, Model& m, uint64_t id, size_t slot, bool big) {
    const sys::ShelfItem* it = m.shelf.Find(id);
    return it ? ThumbOf(c, m, *it, slot, big) : nullptr;
}

void Cover(Canvas& c, ID2D1Bitmap* bmp, ID2D1BitmapBrush* b, const D2D1_RECT_F& r, float radius, float opacity, bool contain) {
    if (!bmp || !b || opacity <= 0 || Width(r) <= 0 || Height(r) <= 0) return;
    D2D1_SIZE_F s = bmp->GetSize();
    if (s.width <= 0 || s.height <= 0) return;
    const auto fit=sys::shelfthumb::Contain(Width(r),Height(r),s.width,s.height);
    float k=contain?fit.w/s.width:(std::max)(Width(r)/s.width,Height(r)/s.height);
    float w=s.width*k,h=s.height*k,ox=r.left+(Width(r)-w)/2,oy=r.top+(Height(r)-h)/2;
    D2D1_RECT_F box = contain ? D2D1_RECT_F{ox, oy, ox + w, oy + h} : r;
    b->SetTransform(D2D1::Matrix3x2F::Scale(k, k) * D2D1::Matrix3x2F::Translation(ox, oy));
    b->SetOpacity(opacity);
    c.Target()->FillRoundedRectangle({box, radius, radius}, b);
}

void Forget() {
    arts.clear();
    ownerArt.clear();ownerTarget=nullptr;
    lost.clear();
    lays.clear(); // code layouts hold this device's brushes
    ink.Reset();
    for (auto& r : roles) r.Reset();
    artTarget = nullptr;
    forgot = true;
}

void Tick(Model& m) {
    if (++frame % kSweepEvery) return;
    for (auto it = arts.begin(); it != arts.end();) {
        bool stale = frame - it->second.used > kIdleFrames || (arts.size() > kArtMax && frame - it->second.used > kSweepEvery);
        if (stale) {m.shelf.ForgetThumb(it->first);lost.erase(it->first);} // scrolled away or gone: made again if it's needed
        it = stale ? arts.erase(it) : std::next(it);
    }
    for (auto it = lays.begin(); it != lays.end();) it = frame - it->second.used > kIdleFrames ? lays.erase(it) : std::next(it);
}

void Para(Canvas& c, const std::wstring& s, const D2D1_RECT_F& r, Weight w, float size, Color col, uint64_t key, bool mono) {
    if (s.empty() || Width(r) <= 0 || Height(r) <= 0) return;
    if (IDWriteTextLayout* l = Layout(s, Width(r), Height(r), w, size, key, mono)) c.Target()->DrawTextLayout({r.left, r.top}, l, Ink(c, col), D2D1_DRAW_TEXT_OPTIONS_CLIP);
}

float ParaHeight(const std::wstring& s, float width, Weight w, float size, uint64_t key, bool mono) {
    constexpr float kTall = 1e5f;
    IDWriteTextLayout* l = s.empty() ? nullptr : Layout(s, width, kTall, w, size, key, mono);
    DWRITE_TEXT_METRICS tm{};
    return l && SUCCEEDED(l->GetMetrics(&tm)) ? tm.height : 0;
}

void Code(Canvas& c, const Theme& t, const std::wstring& s, D2D1_POINT_2F at, float width, uint64_t key, float& height) {
    constexpr float kSize = 12, kTall = 1e5f;
    namespace sk = sys::shelfkind;
    bool dark = theme::Luma(t.text) > 0.5f;
    float hue = theme::FromCol(t.accent).hue, lit = dark ? 0.74f : 0.36f;
    Color cols[sk::kPunct + 1] = {t.text, t.accentHi, theme::Hsl(hue + 130, 0.45f, lit), t.textLow, theme::Hsl(hue + 60, 0.55f, lit), t.textDim}; // strings and numbers lean off the accent
    for (int i = 0; i <= sk::kPunct; ++i) {
        if (!roles[i]) c.Target()->CreateSolidColorBrush(cols[i].D2D(), &roles[i]);
        if (roles[i]) roles[i]->SetColor(cols[i].D2D());
    }
    auto was = lays.find(key);
    IDWriteTextLayout* before = was == lays.end() ? nullptr : was->second.layout.Get();
    IDWriteTextLayout* l = Layout(s, width, kTall, Weight::Regular, kSize, key, true);
    if (!l) return;
    if (l != before) { // colours applied when the layout is made; a reused one keeps them
        for (const sk::Span& sp : sk::Highlight(s))
            if (roles[sp.role]) l->SetDrawingEffect(roles[sp.role].Get(), {sp.at, sp.len});
    }
    DWRITE_TEXT_METRICS tm{};
    height = SUCCEEDED(l->GetMetrics(&tm)) ? tm.height : 0;
    c.Target()->DrawTextLayout(at, l, roles[0] ? roles[0].Get() : Ink(c, t.text), D2D1_DRAW_TEXT_OPTIONS_NONE);
}

void FilePreview(Canvas& c, const D2D1_RECT_F& r, float radius, const Art* art, int glyph, const Theme& t) {
    (void)radius; // no secondary tile, glass or paper effect
    if (art && art->bmp) {
        const auto box=art->icon?Inset(r,2,2):r;
        Cover(c,art->bmp.Get(),art->brush.Get(),box,0,1,true);
    } else c.Icon(glyph,{(r.left+r.right)/2,(r.top+r.bottom)/2},Height(r)*.65f,t.textDim);
}

void PinMark(Canvas& c, D2D1_POINT_2F at, float s, Color col) { // a push pin, drawn: the bundled icons have none
    D2D1_POINT_2F head = {at.x + s * 0.12f, at.y - s * 0.16f}, tip = {at.x - s * 0.32f, at.y + s * 0.38f};
    c.Line(head, tip, col, s * 0.11f);
    c.Line({head.x - s * 0.30f, head.y - s * 0.02f}, {head.x + s * 0.06f, head.y + s * 0.34f}, col, s * 0.16f); // the collar, across the needle
    c.Dot({head.x + s * 0.05f, head.y - s * 0.05f}, s * 0.24f, col);
}

int KindGlyph(const sys::ShelfItem& it) {
    using K = sys::ShelfKind;
    switch (it.kind) {
    case K::Link: return kLinkGlyph;
    case K::Image: return glyph::Image;
    case K::File: return it.files.size() == 1 && it.files[0].dir ? glyph::Folder : glyph::File;
    case K::Color: return kColorGlyph;
    default: return glyph::Note;
    }
}

std::wstring Folder(const std::wstring& path) {
    size_t cut = path.find_last_of(L'\\');
    std::wstring parent = cut == std::wstring::npos || cut == 0 ? path : path.substr(0, cut);
    size_t from = parent.find_last_of(L'\\');
    return from == std::wstring::npos ? parent : parent.substr(from + 1);
}

static std::wstring Scan(const sys::ShelfItem& it) { // Detail's own work, done once per change
    using K = sys::ShelfKind;
    if (it.Stack()) return std::to_wstring(it.files.size()) + (it.kind == K::Image ? L" images" : L" files");
    if (it.HasFiles()) {
        const sys::ShelfFile& f = it.files[0];
        if (f.owned) return L"Image, kept by the shelf";
        if (sys::Shelf::Own(f.path)) return L"Kept by the shelf"; // came as data only: its folder's name says nothing
        if(f.dir)return L"Folder";
        if(f.sizeKnown){
            if(f.sizeBytes<1024)return std::to_wstring(f.sizeBytes)+L" B";
            if(f.sizeBytes<(1ull<<20))return std::to_wstring((f.sizeBytes+512)/1024)+L" KB";
            if(f.sizeBytes<(1ull<<30))return std::to_wstring((f.sizeBytes+(1ull<<19))/(1ull<<20))+L" MB";
            return std::to_wstring((f.sizeBytes+(1ull<<29))/(1ull<<30))+L" GB";
        }
        return L"in "+Folder(f.path);
    }
    if (it.kind == K::Link) return sys::shelfkind::ReadLink(it.text).type;
    if (it.kind == K::Color) return sys::shelfkind::ColorText(it.rgb, 1);
    if (it.Long()) return std::to_wstring(it.textBytes / sizeof(wchar_t)) + L" characters"; // only its start is here to count
    size_t lines = 1, words = 0;
    bool inWord = false;
    for (size_t i = 0; i < it.text.size() && i < kScanMax; ++i) {
        wchar_t ch = it.text[i];
        lines += ch == L'\n';
        bool space = ch == L' ' || ch == L'\n' || ch == L'\t' || ch == L'\r';
        words += !space && !inWord;
        inWord = !space;
    }
    if (it.kind == K::Code) return std::to_wstring(lines) + (lines == 1 ? L" line of code" : L" lines of code");
    return words > 1 ? std::to_wstring(words) + L" words" : std::to_wstring(it.text.size()) + L" characters";
}

static const Facts& FactsOf(const sys::ShelfItem& it) {
    uint64_t sig = Sig(it);
    auto found = facts.find(it.id);
    if (found != facts.end() && found->second.sig == sig) return found->second;
    if (facts.size() >= kFactsMax) facts.clear();
    Facts& f = facts[it.id];
    f.sig = sig;
    f.detail = Scan(it);
    f.head = it.HasFiles() || it.kind==sys::ShelfKind::Link ? std::wstring() : Head(it.text);
    f.link = it.kind == sys::ShelfKind::Link ? sys::shelfkind::ReadLink(it.text) : sys::shelfkind::Link{};
    return f;
}

std::wstring Detail(const sys::ShelfItem& it) { return FactsOf(it).detail; }

// Local vector symbols, not fetched favicons or claims about an exact
// official logo. The URL label separately identifies the verified host.
void LinkOriginBadge(Canvas& c,const Theme& t,D2D1_POINT_2F centre,float size,sys::shelfmeta::ContentSite site) {
    using Site=sys::shelfmeta::ContentSite;
    const auto box=Rect(centre.x-size*.5f,centre.y-size*.5f,size,size);
    const Color badgeInk=t.text;
    c.Fill(box,size*.24f,t.accent.Alpha(.14f));
    if(site==Site::X){
        const float u=size*.22f;
        c.Line({centre.x-u,centre.y-u},{centre.x+u,centre.y+u},badgeInk,size*.085f,false);
        c.Line({centre.x+u,centre.y-u},{centre.x-u,centre.y+u},badgeInk,size*.045f,false);
    }else if(site==Site::YouTube){
        const auto play=Rect(centre.x-size*.31f,centre.y-size*.21f,size*.62f,size*.42f);
        const Color red=theme::Contrast()?t.text:Color::Rgb(0xB7212E);
        c.Fill(play,size*.12f,red);
        c.Icon(glyph::Play,centre,size*.45f,theme::Contrast()?t.card:Color::Rgb(0xffffff),true);
    }else if(site==Site::GitHub){
        // Repository branching symbol, not a copied Octocat mark.
        const float u=size*.19f,r=size*.055f,w=size*.05f;
        const D2D1_POINT_2F a{centre.x-u,centre.y-u},b{centre.x-u,centre.y+u},d{centre.x+u,centre.y-u};
        c.Line({a.x,a.y+r},{b.x,b.y-r},badgeInk,w);
        c.Line({b.x+r,b.y-r},{d.x-r,d.y+r},badgeInk,w);
        for(auto p:{a,b,d})c.Ring(p,r,badgeInk,w);
    }else if(site==Site::Facebook||site==Site::Instagram||site==Site::Reddit||site==Site::LinkedIn){
        // Local monograms are descriptive, not downloaded favicons.
        const auto mark=std::wstring(sys::shelfmeta::ContentMark(site));
        c.Text(mark,box,Weight::Medium,size*.54f,badgeInk,Align::Center);
    }else c.Icon(kLinkGlyph,centre,size*.62f,t.accentHi);
}
int SourceGlyph(const std::wstring& source){
    using K=sys::shelfmeta::OwnerKind;
    switch(sys::shelfmeta::DescribeOwner(source).kind){
        case K::Files:return glyph::Folder;
        case K::Browser:return glyph::Web;
        case K::Editor:return glyph::Note;
        case K::Chat:return glyph::Chat;
        case K::Terminal:return glyph::Pc;
        case K::Relay:return glyph::Copy;
        case K::Unavailable:case K::DropUnknown:case K::DropContext:return glyph::Copy;
        default:return glyph::Window;
    }
}

void DrawSourceIcon(Canvas& c,Model& m,const std::wstring& source,D2D1_POINT_2F centre,float size,Color dim){
    if(ownerTarget!=c.Target()){ownerArt.clear();ownerTarget=c.Target();}
    const auto key=sys::shelfmeta::Lower(sys::shelfmeta::Source(source));
    auto pixels=m.shelf.SourceIcon(source);
    if(!pixels||pixels->size()!=32u*32u){
        ownerArt.erase(key);
        c.Icon(SourceGlyph(source),centre,size,dim);
        return;
    }
    if(ownerArt.size()>=sys::Shelf::kOwnerIconMax&&!ownerArt.count(key))ownerArt.clear();
    auto& art=ownerArt[key];
    if(art.pixels!=pixels){
        art.bitmap.Reset();art.pixels=pixels;
        const auto props=D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM,D2D1_ALPHA_MODE_PREMULTIPLIED));
        c.Target()->CreateBitmap({32,32},pixels->data(),32*4,props,&art.bitmap);
    }
    if(art.bitmap)c.Target()->DrawBitmap(art.bitmap.Get(),Rect(centre.x-size*.5f,centre.y-size*.5f,size,size),1,D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
    else c.Icon(SourceGlyph(source),centre,size,dim);
}

void Card(PageCtx& p, const D2D1_RECT_F& r, const sys::ShelfItem& it, float hover, bool target) {
    using K = sys::ShelfKind;
    Canvas& c = p.ui.C();
    const Theme& t = p.shell;
    Model& m = p.m;
    // The hit area stays constant; selection uses a single, clear outline.
    c.Fill(r, kRadius, t.card.Mix(t.cardHi, .22f + .42f * hover));
    D2D1_RECT_F in = Inset(r, 10, 9);
    auto source=sys::shelfmeta::SourceShort(it.sourceApp);
    const auto* collection=m.shelf.FindCollection(it.collection);
    const bool imageCard=it.kind==K::Image&&!it.Stack();
    const float noteRoom=imageCard&&!it.note.empty()?14.f:0.f;
    bool collectionIcon=false;
    if(collection){
        const auto combined=source+L" · "+collection->name;
        if(c.Measure(combined,Weight::Regular,10.5f)<=Width(in)-37-noteRoom)source=combined;
        else collectionIcon=true;
    }
    // Same compact metadata row; real cached owner icon when verified.
    DrawSourceIcon(c,m,it.sourceApp,{in.left+6.f,in.bottom-7},12,t.textDim);
    c.Text(source,Rect(in.left+14,in.bottom-14,(std::max)(0.f,Width(in)-37-noteRoom-(collectionIcon?14.f:0.f)),14),Weight::Regular,10.5f,t.textDim);
    if(noteRoom>0)c.Icon(glyph::Edit,{in.right-29,in.bottom-7},10,t.accentHi);
    if(collectionIcon)c.Icon(glyph::Folder,{in.right-29-noteRoom,in.bottom-7},11,t.accentHi);
    c.Icon(kOpenGlyph,{r.right-16,r.bottom-16},13,t.textDim);
    in.bottom-=16; // independent metadata line, never drawn over the preview or note
    uint64_t key = it.id << 4;
    const Art* art = it.HasFiles() && !it.Stack() ? ThumbOf(c, m, it, 0, false) : nullptr;
    const wchar_t* gone = Missing(m, it);
    bool bleed = false; // images have their own content pane; metadata always has a flat footer
    Color dim = t.textDim;
    const bool imageFull=imageCard&&art&&!art->icon&&!gone;
    if (imageFull) {
        // Whole image, directly on one flat card. Reserve a compact footer;
        // avoid decorative plates, extra insets and corner clipping.
        const D2D1_RECT_F pic={r.left+5,r.top+5,r.right-5,in.bottom-18};
        Cover(c,art->bmp.Get(),art->brush.Get(),pic,0,1,true);
        const auto count=it.count>1?L"×"+std::to_wstring(it.count):std::wstring();
        const float countW=count.empty()?0.f:c.Measure(count,Weight::Medium,10)+6;
        c.Text(it.Name(),Rect(in.left,in.bottom-16,Width(in)-countW,16),Weight::Medium,11.5f,t.text);
        if(!count.empty())c.Text(count,Rect(in.right-countW,in.bottom-16,countW,16),Weight::Medium,10,t.textDim,Align::Right);
    } else if (it.Stack()) {
        const float side=(std::min)(42.f,Width(in)*.38f);
        auto tile=Rect(in.left,in.top+13,side,side);
        // The virtual folder is recognizably different from a single file.
        c.Fill(tile,8,t.accent.Alpha(.12f));
        c.Icon(glyph::Folder,{tile.left+side*.5f,tile.top+side*.5f},side*.78f,t.accentHi,true);
        auto count=std::to_wstring(it.files.size());
        c.Dot({tile.right-5,tile.bottom-5},10,t.accent);
        c.Text(count,Rect(tile.right-15,tile.bottom-15,20,20),Weight::Medium,10,t.onAccent,Align::Center);
        c.Text(L"Stack",Rect(tile.right+7,in.top+15,Width(in)-side-7,18),Weight::Semi,12,t.text);
        c.Text(it.files[0].name,Rect(tile.right+7,in.top+33,Width(in)-side-7,18),Weight::Regular,10.5f,t.textDim);
        Foot(c,in,KindGlyph(it),nullptr,gone?std::wstring(gone):Detail(it),dim);
    } else if (it.HasFiles()) { // one file: its icon on frosted glass
        const float kTile=(std::max)(22.f,(std::min)(40.f,Height(in)-48));
        float cx = (r.left + r.right) / 2;
        D2D1_RECT_F tile = Rect(cx - kTile / 2, in.top + 2, kTile, kTile);
        FilePreview(c, tile, 9, art, KindGlyph(it), t);
        if (gone) c.Fill(tile, 13, t.card.Alpha(kGoneVeil));
        c.Text(it.Name(), Rect(in.left, tile.bottom + 3, Width(in), 17), Weight::Medium, 12, gone ? t.textDim : t.text, Align::Center);
        c.Text(gone ? std::wstring(gone) : Detail(it), Rect(in.left, tile.bottom + 20, Width(in), 14), Weight::Light, 10.5f, dim, Align::Center);
    } else if (it.kind == K::Color) {
        D2D1_RECT_F sw = {in.left, in.top, in.right, in.bottom - kFootH - 20};
        c.Fill(sw, 11, Color::Rgb(it.rgb));
        c.Stroke(sw, 11, kWhite.Alpha(0.18f), 1);
        c.Text(sys::shelfkind::ColorText(it.rgb, 0), Rect(in.left, sw.bottom + 4, Width(in), 16), Weight::Medium, 12.5f, t.text);
        Foot(c, in, kColorGlyph, nullptr, Detail(it), dim);
    } else if (it.kind == K::Link) {
        const sys::shelfkind::Link& l = FactsOf(it).link;
        D2D1_POINT_2F b = {in.left + 11, in.top + 11};
        LinkOriginBadge(c,t,b,22,l.origin);
        c.Text(l.site, Rect(in.left + 28, in.top + 2, Width(in) - 28, 18), Weight::Medium, 12, t.text);
        const auto& heading = it.copiedTitle.empty() ? it.copiedDescription : it.copiedTitle;
        Para(c, heading.empty() ? l.title : heading, {in.left, in.top + 28, in.right, in.bottom - kFootH - 4}, Weight::Regular, 12, t.text.Mix(t.textDim, 0.2f), key | 1);
        Foot(c,in,0,L"↗",heading.empty() ? L"Address · "+l.type : L"Copied HTML",dim);
    } else {
        bool code = it.kind == K::Code;
        Para(c, FactsOf(it).head, {in.left, in.top, in.right, in.bottom - kFootH - 4}, Weight::Regular, code ? 10.5f : 12, code ? t.text.Mix(t.textDim, 0.35f) : t.text,
             key | 2, code);
        Foot(c, in, code ? 0 : glyph::Note, L"</>", Detail(it), dim);
    }
    if (!it.note.empty()&&!imageFull) { // image notes are indicated in the source row, full text in details
        D2D1_RECT_F nr = Rect(in.left, in.bottom - kFootH, Width(in), kFootH);
        c.Fill(Inset(nr, -6, -2), 6, bleed ? Color{0, 0, 0, 0.55f} : t.cardHi.Mix(t.accent, 0.10f)); // over the footer it replaces
        c.Icon(glyph::Edit, {nr.left + 6, nr.top + kFootH / 2}, 11, bleed ? kWhite : t.accentHi);
        c.Text(it.note, Rect(nr.left + 16, nr.top, Width(nr) - 16, kFootH), Weight::Regular, 10.5f, bleed ? kWhite : t.accentHi);
    }
    c.Stroke(r,kRadius,target?t.accentHi:t.hairTop.Mix(t.accent.Alpha(.72f),hover),target?1.6f:1);
    Badges(c, t, r, it, hover, bleed,imageFull);
}

bool MatchesScope(const sys::ShelfItem& it,const View& v) {
    if(!sys::shelfmeta::MatchesCollection(it.collection,v.collection))return false;
    if(v.sourceFilter.empty())return true;
    if(v.sourceFilter==L"\x1f")return it.sourceApp.empty();
    return sys::shelfmeta::Lower(it.sourceApp)==sys::shelfmeta::Lower(v.sourceFilter);
}

void Toast(View& v, double now, const std::wstring& s) {
    v.toast = s;
    v.toastAt = now;
}

bool Matches(const sys::ShelfItem& it, int filter, const std::wstring& query) {
    if (filter > 0 && (int)it.kind != filter - 1) return false;
    if (query.empty()) return true;
    auto has = [&](const std::wstring& s) {
        int n = (int)(std::min)(s.size(), kScanMax);
        return n && FindNLSStringEx(LOCALE_NAME_USER_DEFAULT, FIND_FROMSTART | LINGUISTIC_IGNORECASE | LINGUISTIC_IGNOREDIACRITIC, s.c_str(), n, query.c_str(),
                                    (int)query.size(), nullptr, nullptr, nullptr, 0) >= 0;
    };
    if (has(it.text) || has(it.note) || has(it.sourceApp) || has(sys::shelfmeta::SourceLabel(it.sourceApp))) return true;
    for (const auto& f : it.files)
        if (has(f.name)) return true;
    if (it.kind == sys::ShelfKind::Link) {
        sys::shelfkind::Link l = sys::shelfkind::ReadLink(it.text);
        return has(l.title) || has(l.site);
    }
    return false;
}

}

void ForgetShelfArt() { shelfui::Forget(); } // the device is going: its bitmaps and brushes with it
