#pragma once
// the shelf page's insides, shared by page_shelf*.cpp only
#include <string>
#include <vector>

#include "glyphs.h"
#include "page_sheet.h"
#include "shelf_marquee.h"

namespace shelfui {

constexpr float kRadius = 12; // card corners
constexpr float kGap = 10; // between cards
constexpr float kDragStart = 6; // moved this far while pressed: a carry, not a tap
constexpr double kToastSec = 1.6; // a short word that something happened
constexpr int kLinkGlyph = 0xE80B, kColorGlyph = 0xE91C, kSearchGlyph = 0xE8B6, kOpenGlyph = 0xE5CC; // in the bundled subset

enum Action { // what a right-click menu, the preview's buttons and the clear menu do
    kPaste, kPastePlain, kCopy, kNote, kPin, kPreview, kDelete, kOpen, kCopyClean, kHex, kRgb, kHsl, kShowFolder, kCopyPath, kSaveImages, kUngroup, kRetryMissing, kReadPage,
    kClearHour, kClearDay, kClearAll, kSplitPicked, kDropPicked, kMoveCollection, kSendCopy, kSendMove, kSendZip, kConvertMenu, kConvertTo
};
constexpr int kSmaller = 100; // kConvertTo's arg past a format: that format, made smaller
constexpr UINT kSmallerSide = 1920, kSmallerVideo = 1280; // a picture's longer side; 720p's

struct View { // what the page remembers between frames
    int filter = 0; // 0 all, else a ShelfKind + 1
    bool history=true, seenHistory=false; // Saved and automatic history are exclusive views
    uint32_t collection = sys::shelfmeta::kAll, seenCollection = sys::shelfmeta::kAll;
    std::wstring sourceFilter, seenSource;
    // 1=collection library, 2=move card, 3=source picker
    int libraryPanel=0;
    uint64_t moveCard=0, focusCard=0;
    uint32_t confirmCollection=0;
    float libraryScroll=0;
    bool revealFocus=false, moveError=false;
    float scroll = 0;
    bool scopeScrollReset = false; // new content starts at its top immediately
    cove::shelfselect::Selection selectedCards;
    cove::shelfselect::Gesture marquee,stackMarquee;
    bool selectMode=false,stackSelectMode=false; // explicit content-selection mode
    uint64_t selectAnchor=0,stackMarqueeOwner=0,stackMarqueeVersion=0;
    uint64_t preview = 0; // the card open full size
    std::vector<bool> picks; // its files picked
    float pvScroll = 0;
    uint64_t menu = 0; // the card a right-click menu is open for
    bool clearMenu = false;
    bool convMenu = false; // the right-click menu shows the formats instead
    std::wstring front; // the folder in the explorer window in front when the menu opened: where copy, move and zip go
    D2D1_POINT_2F menuAt{};
    double menuSince = -10; // the frame it opened on: that frame's own click doesn't close it
    float menuScroll=0; // overflow actions in a short/narrow panel
    uint64_t carry = 0; // a card carried inside the panel, onto another to stack them
    int carrySlot = -1; // a file carried out of the open stack
    bool carried = false; // this press became a carry: its release is no tap
    uint64_t copiedId = 0;
    double copiedAt = -10;
    std::wstring toast;
    double toastAt = -10;
    double agedAt = -10;
    uint64_t seenVer = 0; // what the lists below were made from
    int seenFilter = -1;
    std::wstring seenQuery;
    std::vector<size_t> pinned, recent; // indexes into the shelf's items, in order
};
View& V();
// Shared pixel-independent controller for both the Shelf and expanded stack grid.
bool UpdateMarquee(PageCtx& p,cove::shelfselect::Gesture& gesture,cove::shelfselect::Selection& selected,
                   const std::vector<cove::shelfselect::Tile>& tiles,const D2D1_RECT_F& view,
                   const char* control,float& scroll,float& shown,const char* scrollId,bool live,bool rail,bool selectMode,float contentHeight);
void DrawMarquee(PageCtx& p,const cove::shelfselect::Gesture& gesture);
inline cove::shelfselect::Box SelectionBox(const D2D1_RECT_F& r){return {r.left,r.top,r.right,r.bottom};}
inline Color Recessed(const Theme& t,Color outer){
    if(theme::Contrast())return outer;
    const float luma=theme::Luma(outer);
    if(luma<.025f)return outer.Mix(t.card.Alpha(outer.a),.25f);
    return outer.Mix(Color{0,0,0,outer.a},luma>.35f?.075f:.18f);
}

struct Art { // a preview on this device
    ComPtr<ID2D1Bitmap> bmp; // one real thumbnail, no blurred paper overlay
    ComPtr<ID2D1BitmapBrush> brush;
    bool icon = false; // plain type icon
    size_t bytes=0;
    UINT sourceW=0,sourceH=0;
    uint64_t access=0; // per-read LRU order
    uint32_t used = 0;
};
const Art* Thumb(Canvas& c, Model& m, uint64_t id, size_t slot, bool big); // null until the worker has it, or when there's none
void Cover(Canvas& c, ID2D1Bitmap* bmp, ID2D1BitmapBrush* b, const D2D1_RECT_F& r, float radius, float opacity, bool contain = false);
void Forget(); // the device is going
void Tick(Model& m); // once a frame: previews unused for a while let go

void Para(Canvas& c, const std::wstring& s, const D2D1_RECT_F& r, Weight w, float size, Color col, uint64_t key, bool mono = false); // wrapped, cached by key
float ParaHeight(const std::wstring& s, float width, Weight w, float size, uint64_t key, bool mono = false);
void Code(Canvas& c, const Theme& t, const std::wstring& s, D2D1_POINT_2F at, float width, uint64_t key, float& height); // highlighted, for the open preview

void FilePreview(Canvas& c, const D2D1_RECT_F& r, float radius, const Art* art, int glyph, const Theme& t); // flat icon/preview
void PinMark(Canvas& c, D2D1_POINT_2F at, float size, Color col);
void LinkOriginBadge(Canvas& c, const Theme& t, D2D1_POINT_2F centre, float size, sys::shelfmeta::ContentSite site);
int KindGlyph(const sys::ShelfItem& it);
int SourceGlyph(const std::wstring& source);
void DrawSourceIcon(Canvas& c,Model& m,const std::wstring& source,D2D1_POINT_2F centre,float size,Color dim);
std::wstring Detail(const sys::ShelfItem& it); // the quiet line under a card's name
std::wstring Folder(const std::wstring& path); // the folder a file sits in, by name
void Card(PageCtx& p, const D2D1_RECT_F& r, const sys::ShelfItem& it, float hover, bool target); // the card's face
void Toast(View& v, double now, const std::wstring& s);

void Preview(PageCtx& p, const D2D1_RECT_F& area, bool live); // the card open full size, over the grid
void Menu(PageCtx& p, const D2D1_RECT_F& area); // the right-click menu, or the clear menu
void NoteBar(PageCtx& p, const D2D1_RECT_F& area); // a note being typed
void Do(PageCtx& p, uint64_t id, Action a, const std::vector<size_t>& picks = {}, int arg = 0); // one action on one card; arg: kConvertTo's format
bool Matches(const sys::ShelfItem& it, int filter, const std::wstring& query);
bool MatchesScope(const sys::ShelfItem& it,const View& v);

}
