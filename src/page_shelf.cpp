#include "text_entry.h"
// The shelf: whatever was dropped on the island and, when switched on, everything copied. Cards newest first, pinned ones on top of
// each filter. Tap one card to copy, a stack to browse; right-click for the rest, carry cards together or out of the panel.
#include <windows.h>
#include <shellapi.h>

#include <cmath>
#include <algorithm>
#include <iterator>
#include <unordered_set>

#include "anim.h"
#include "shelf_ui.h"
#include "shelf_filter_layout.h"
#include "shelf_visible_rows.h"
#include "shelf_provenance.h"

using namespace shelfui;

namespace {

constexpr float kRowH = 30; // the search field and the clear button
constexpr float kChipH = cove::kShelfChipHeight;
constexpr float kSearchW = 210; // a wide panel: the search beside the filters
constexpr float kClearW = 66;
constexpr float kCardMin = 132, kCardH = 116, kCardTallH = 124;
constexpr float kHeadH = 22; // the pinned and recent labels
constexpr double kCopiedSec = 1.4; // the tick that says it's on the clipboard
constexpr double kAgeEvery = 1.0; // seconds between auto-delete looks while the page shows
constexpr float kGhostW = 150, kGhostH = 40; // a carried card under the mouse
constexpr float kToastH = 30, kUndoW = 58; // the word at the bottom, and the button on it
constexpr float kPreviewLift = 44, kNoteLift = 56; // it stays off an open card's buttons and the note being typed
constexpr float kOutSlack = 8; // past the page this far while carrying: the drag leaves the panel
const wchar_t* const kFilters[] = {L"All", L"Text", L"Links", L"Images", L"Files", L"Colors", L"Code"};
constexpr int kFilterN = (int)(sizeof(kFilters) / sizeof(kFilters[0]));

void Refilter(View& v, Model& m) { // only when the shelf, the filter or the search changed
    if(v.collection!=sys::shelfmeta::kAll&&v.collection&&!m.shelf.FindCollection(v.collection))v.collection=sys::shelfmeta::kAll;
    if (v.seenVer == m.shelf.Version() && v.seenFilter == v.filter && v.seenQuery == m.shelfQuery &&
        v.seenCollection==v.collection&&v.seenSource==v.sourceFilter&&v.seenHistory==v.history) return;
    if(v.seenFilter!=v.filter||v.seenQuery!=m.shelfQuery||v.seenCollection!=v.collection||v.seenSource!=v.sourceFilter||v.seenHistory!=v.history){
        v.scroll=0;v.scopeScrollReset=true;v.focusCard=0;v.selectedCards.clear();v.marquee.End();v.selectAnchor=0;
    }else if(v.marquee.active){
        // A new copied card or expiry can move the grid during a drag; cancel
        // instead of silently selecting different cards.
        v.marquee.Cancel(v.selectedCards);
    }
    v.seenCollection=v.collection;v.seenSource=v.sourceFilter;v.seenHistory=v.history;
    v.seenVer = m.shelf.Version();
    v.seenFilter = v.filter;
    v.seenQuery = m.shelfQuery;
    v.pinned.clear();
    v.recent.clear();
    const auto& items = m.shelf.Items();
    cove::shelfselect::Selection stillSelected;
    for(size_t i=0;i<items.size();++i)if(MatchesScope(items[i],v)&&Matches(items[i],v.filter,m.shelfQuery)){
        (items[i].pinned?v.pinned:v.recent).push_back(i);
        if(v.selectedCards.contains(items[i].id))stillSelected.insert(items[i].id);
    }
    v.selectedCards=std::move(stillSelected);
}

void SearchField(PageCtx& p, const D2D1_RECT_F& r, bool live) {
    Ui& ui = p.ui;
    Canvas& c = ui.C();
    const Theme& t = p.shell;
    Model& m = p.m;
    bool focus = m.shelfField == Model::kShelfSearch;
    bool clear = !m.shelfQuery.empty();
    D2D1_RECT_F field = {r.left, r.top, r.right - (clear ? 30 : 0), r.bottom};
    const auto id=Ui::Id("sh.search");
    Ui::Hit h=live?ui.Button(id,field):Ui::Hit{};if(live)ui.MarkText(id);
    float rad = Height(r) / 2;
    c.Fill(r, rad, t.track.Alpha(0.7f));
    c.Stroke(r, rad, focus ? t.accent : h.hover ? t.text.Alpha(0.4f) : t.hairTop, focus ? 1.5f : 1);
    c.Icon(kSearchGlyph, {r.left + 15, (r.top + r.bottom) / 2}, 16, focus ? t.accentHi : t.textDim);
    D2D1_RECT_F text = {r.left + 30, r.top, field.right - 8, r.bottom};
    if (focus) {
        cove::text_entry::Draw(ui,t,id,text,m.shelfQuery,m.EditFor(Model::kTextShelfSearch),!m.textFocusSuspended,L"Search",Weight::Regular,12);
        if (ui.In().pressed && !Inside(r, ui.In().mouse)) m.shelfField = Model::kShelfNone; // clicked away: the search stays, the keyboard goes back
    } else {
        c.Text(clear ? m.shelfQuery : L"Search", text, Weight::Regular, 12, clear ? t.text : t.textLow);
    }
    if (h.clicked && !focus) {
        if (m.shelfField == Model::kShelfNote) m.CommitShelfNote();
        m.shelfField = Model::kShelfSearch;
    }
    if (clear && w::IconBtn(ui, t, Ui::Id("sh.search.x"), {r.right - 15, (r.top + r.bottom) / 2}, 26, glyph::Close, 15, live)) m.shelfQuery.clear();
}

std::array<float,kFilterN> MeasureFilters() {
    std::array<float,kFilterN> widths{};
    widths.fill(8.f); // 32 DIP icon targets, with the same responsive wrapping
    return widths;
}

void Filters(PageCtx& p, const D2D1_RECT_F& r, const cove::ShelfChipLayout<kFilterN>& layout, bool live) {
    auto& ui=p.ui;auto& c=ui.C();auto& v=V();const auto& t=p.shell;
    constexpr int marks[]={glyph::Dashboard,glyph::Note,kLinkGlyph,glyph::Image,glyph::File,kColorGlyph,0};
    std::array<Ui::Hit,kFilterN> hits{};
    std::array<D2D1_RECT_F,kFilterN> boxes{};
    int chosen=v.filter;
    // First collect every press; neither the old underline nor the old list
    // is painted after the new selection has been resolved.
    for(int i=0;i<kFilterN;++i){
        const auto& slot=layout.slots[i];
        const auto box=Rect(r.left+slot.x,r.top+slot.y,slot.width,kChipH);
        boxes[i]=box;
        hits[i]=live?ui.Button(Ui::Id("sh.filter",i),box):Ui::Hit{};
        if(live)ui.Name(kFilters[i]);
        if(hits[i].clicked)chosen=i;
    }
    if(chosen!=v.filter){v.filter=chosen;v.scopeScrollReset=true;v.scroll=0;v.focusCard=0;ui.Wake();}
    for(int i=0;i<kFilterN;++i){
        const auto& box=boxes[i];const auto& hit=hits[i];const bool on=v.filter==i;
        if(live)ui.MarkToggle(Ui::Id("sh.filter",i),on);
        if(on||hit.hover)c.Fill(box,8,on?t.accent.Alpha(.14f):t.cardHi);
        if(on)c.Line({box.left+8.f,box.bottom-2.f},{box.right-8.f,box.bottom-2.f},t.accentHi,2.f);
        const auto ink=on?t.accentHi:t.textDim;
        const D2D1_POINT_2F center{(box.left+box.right)/2,(box.top+box.bottom)/2};
        if(i==6){
            // Familiar code brackets without loading any additional icon font.
            const auto x=center.x,y=center.y;
            c.Line({x-4,y-5},{x-8,y},ink,1.5f);c.Line({x-8,y},{x-4,y+5},ink,1.5f);
            c.Line({x+4,y-5},{x+8,y},ink,1.5f);c.Line({x+8,y},{x+4,y+5},ink,1.5f);
            c.Line({x+2,y-6},{x-2,y+6},ink,1.4f);
        }else c.Icon(marks[i],center,17.f,ink);
    }
}

void CardActions(PageCtx& p,const D2D1_RECT_F& remove,const D2D1_RECT_F& preview,
                 const Ui::Hit& xh,const Ui::Hit& oh,bool showRemove){
    Canvas& c=p.ui.C();const Theme& t=p.shell;
    auto center=[](const D2D1_RECT_F& r){return D2D1_POINT_2F{(r.left+r.right)*.5f,(r.top+r.bottom)*.5f};};
    if(showRemove){
        if(xh.hover||xh.down)c.Fill(Inset(remove,1,1),7,t.track);
        c.Icon(glyph::Close,center(remove),14,xh.hover?t.text:t.textDim);
    }
    if(oh.hover||oh.down)c.Fill(Inset(preview,1,1),7,t.accent);
    c.Icon(kOpenGlyph,center(preview),16,oh.hover||oh.down?t.onAccent:t.textDim);
}

bool Slot(PageCtx& p, const D2D1_RECT_F& r, const D2D1_RECT_F& view, const sys::ShelfItem& it, bool live, uint64_t& target) { // false once the card is gone
    Ui& ui = p.ui;
    Canvas& c = ui.C();
    const Theme& t = p.shell;
    Model& m = p.m;
    View& v = V();
    uint32_t id = Ui::Id("sh.card", (int)it.id);
    D2D1_POINT_2F ms = ui.In().mouse, ps = ui.In().pressPos;
    D2D1_RECT_F seen = {r.left, (std::max)(r.top, view.top), r.right, (std::min)(r.bottom, view.bottom)}; // only the part in view takes clicks
    bool over = live && !v.carry && Inside(seen, ms);
    const auto lane=cove::ShelfCardActions(r.right);
    constexpr float btn=cove::kShelfCardAction;
    const float rowY=r.bottom-cove::kShelfActionEdge-btn;
    const auto xr=Rect(lane.removeLeft,rowY,btn,btn),orr=Rect(lane.previewLeft,rowY,btn,btn);
    const uint32_t removeId=Ui::Id("sh.x",(int)it.id),openId=Ui::Id("sh.open",(int)it.id);
    const bool selecting=v.selectMode||!v.selectedCards.empty();
    const bool ctrl=(GetKeyState(VK_CONTROL)&0x8000)!=0,shift=(GetKeyState(VK_SHIFT)&0x8000)!=0;
    const bool actionLive=live&&!selecting&&!ctrl&&!shift&&!v.carry&&xr.top>=view.top&&xr.bottom<=view.bottom;
    const auto xh=actionLive?ui.Button(removeId,xr):Ui::Hit{};
    if(actionLive)ui.Name(L"Remove card",it.Name());
    const auto oh=actionLive?ui.Button(openId,orr):Ui::Hit{};
    if(actionLive)ui.Name(L"Preview card",it.Name());
    Ui::Hit h=live?ui.Button(id,seen):Ui::Hit{};
    if(live){
        auto detail=sys::shelfmeta::SourceDetail(it.sourceApp);
        if(const auto* collection=m.shelf.FindCollection(it.collection))detail+=L" · Collection: "+collection->name;
        if(it.Stack())detail+=L" · Open stack";
        if(it.count>1)detail+=L" · Added "+std::to_wstring(it.count)+L" times";
        if(it.pinned)detail+=L" · Pinned";
        if(selecting){ui.Mark(Ui::Role::Toggle,v.selectedCards.contains(it.id));detail+=v.selectedCards.contains(it.id)?L" · Selected":L" · Not selected";}
        ui.Name(it.Name(),detail);
    }
    h.hover = h.hover && !xh.hover && !oh.hover;
    if (live&&!selecting&&!ctrl&&!shift&&ui.IsActive(id) && ui.In().down && !v.carried && std::hypot(ms.x - ps.x, ms.y - ps.y) > kDragStart) {
        v.carry = it.id; // carried inside the panel first: onto another card it stacks, out of the panel it drops anywhere
        v.carried = true;
    }
    const auto* carried=m.shelf.Find(v.carry);
    bool overFileCard=carried&&carried->HasFiles()&&it.HasFiles()&&v.carrySlot<0&&v.carry!=it.id&&Inside(seen,ms);
    bool aimed=overFileCard&&m.shelf.CanMerge(v.carry,it.id);
    if(overFileCard)target=it.id;
    float hover = ui.Smooth(id + 1, h.hover || (ui.IsActive(id) && !v.carry) ? 1.0f : 0, 16);
    float press = ui.Smooth(id + 2, h.down && !v.carried ? 1.0f : 0, 26);
    D2D1_RECT_F body = Inset(r, 1.5f * press, 1.5f * press);
    const bool picked=v.selectedCards.contains(it.id);
    Card(p,body,it,hover,aimed||v.focusCard==it.id||picked);
    if(picked){
        c.Fill(body,kRadius,t.accent.Alpha(.1f));
        c.Stroke(Inset(body,1,1),kRadius,t.accentHi,2.f);
        D2D1_POINT_2F mark{body.left+14,body.top+14};
        c.Dot(mark,9,t.accent);c.Icon(glyph::Check,mark,12,t.onAccent,true);
    }
    if (v.carry == it.id) c.Fill(body, kRadius, t.card.Alpha(0.6f)); // its place, while it's carried
    if (v.copiedId == it.id && ui.Now() - v.copiedAt < kCopiedSec) { // a tick while it's fresh on the clipboard
        D2D1_POINT_2F o = {(r.left + r.right) / 2, (r.top + r.bottom) / 2};
        c.Dot(o, 20, t.accent);
        c.Icon(glyph::Check, o, 22, t.onAccent, true);
        ui.KeepAlive();
    }
    if(!selecting)CardActions(p,xr,orr,xh,oh,over||xh.hover||xh.down||ui.Focused()==removeId);
    if (xh.clicked) {
        if (v.preview == it.id) v.preview = 0;
        m.shelf.Remove(it.id); // the card goes; a file stays where it was
        ui.Wake();
        return false;
    }
    if (oh.clicked) {
        v.preview = it.id;
        v.picks.assign(it.files.size(), false);
        v.pvScroll = 0;
    }
    if(h.clicked&&!v.carried){
        v.focusCard=it.id;
        if(shift){
            std::vector<uint64_t> order;
            const auto& cards=m.shelf.Items();
            for(const auto* part:{&v.pinned,&v.recent})for(auto i:*part)if(i<cards.size())order.push_back(cards[i].id);
            cove::shelfselect::PickRange(v.selectedCards,order,v.selectAnchor,it.id,ctrl);
            if(!v.selectAnchor)v.selectAnchor=it.id;
        }else if(ctrl){cove::shelfselect::Toggle(v.selectedCards,it.id);v.selectAnchor=it.id;}
        else if(v.selectMode){cove::shelfselect::Toggle(v.selectedCards,it.id);v.selectAnchor=it.id;}
        else if(selecting){v.selectedCards={it.id};v.selectAnchor=it.id;}
        else Do(p,it.id,it.Stack()?kPreview:kCopy);
        ui.Wake();
    }
    if (live && !v.carry && ui.RClick(seen)) {
        v.menu = it.id;
        v.clearMenu = v.convMenu = false;
        v.front = it.HasFiles() ? sys::FileJob::FrontFolder(nullptr) : L""; // asked once, as it opens: the window behind may change after
        v.menuAt = ms;
        v.menuSince = ui.Now();v.menuScroll=0;ui.Snap(Ui::Id("sh.menu.scroll"),0.f);
    }
    return true;
}

void Grid(PageCtx& p,const D2D1_RECT_F& bounds,bool live){
    const auto view=Inset(bounds,6,6);
    Ui& ui = p.ui;
    Canvas& c = ui.C();
    const Theme& t = p.shell;
    Model& m = p.m;
    View& v = V();
    const auto& items = m.shelf.Items();
    if(Height(view)<=1||Width(view)<=30)return;
    c.Fill(bounds,12,Recessed(t,t.bg));
    if(theme::Contrast())c.Stroke(Inset(bounds,1,1),12,t.hairTop,1.f);
    bool tall=Height(p.area)>Width(p.area);
    // A fixed lane keeps the rail outside the cards even as rows appear.
    const float available=Width(view)-14.f;
    int cols=tall?2:(std::max)(2,(int)((available+kGap)/(kCardMin+kGap)));
    float cw=(available-(cols-1)*kGap)/cols,ch=tall?kCardTallH:kCardH;
    auto rows = [&](size_t n) { return (float)((n + cols - 1) / cols); };
    bool heads = !v.pinned.empty();
    float content = (heads ? kHeadH + rows(v.pinned.size()) * (ch + kGap) + (v.recent.empty() ? 0 : kHeadH) : 0) + rows(v.recent.size()) * (ch + kGap) - kGap;
    if(v.revealFocus){
        float start=heads?kHeadH:0;
        auto reveal=[&](const std::vector<size_t>& list,float y){
            for(size_t k=0;k<list.size();++k)if(list[k]<items.size()&&items[list[k]].id==v.focusCard){
                float at=y+static_cast<float>(k/cols)*(ch+kGap);
                if(at<v.scroll)v.scroll=at;
                if(at+ch>v.scroll+Height(view))v.scroll=at+ch-Height(view);
                return true;
            }
            return false;
        };
        if(!reveal(v.pinned,start))reveal(v.recent,heads?start+rows(v.pinned.size())*(ch+kGap)+kHeadH:0);
        v.scroll=std::clamp(v.scroll,0.f,(std::max)(0.f,content-Height(view)));
        ui.Snap(Ui::Id("sh.scroll"),v.scroll);
        v.revealFocus=false;
    }
    const bool blocked=ui.Blocked();
    ui.Block(blocked||!live); // a preview/menu owns the pointer, not the obscured grid rail
    if(v.scopeScrollReset){ui.Snap(Ui::Id("sh.scroll"),0.f);v.scopeScrollReset=false;}
    float off=sheet::Scroll(ui,"sh.scroll",v.scroll,view,content,live&&!v.marquee.active);
    std::vector<cove::shelfselect::Tile> selectionTiles;
    if((ui.In().pressed||v.marquee.active)&&live&&!v.carry){
        selectionTiles.reserve(v.pinned.size()+v.recent.size());
        float top=view.top; // absolute content coordinates; include off-screen rows
        for(const auto* part:{&v.pinned,&v.recent}){
            if(heads&&!part->empty())top+=kHeadH;
            for(size_t k=0;k<part->size();++k){
                const auto card=Rect(view.left+(k%cols)*(cw+kGap),top+(k/cols)*(ch+kGap),cw,ch);
                if((*part)[k]>=items.size())continue;
                selectionTiles.push_back({items[(*part)[k]].id,SelectionBox(card)});
            }
            top+=rows(part->size())*(ch+kGap);
        }
    }
    const bool hadMarquee=v.marquee.active;
    const bool marqueeOwn=UpdateMarquee(p,v.marquee,v.selectedCards,selectionTiles,view,"sh.marquee",v.scroll,off,"sh.scroll",live&&!v.carry,content>Height(view),v.selectMode,content);
    if(hadMarquee||marqueeOwn)v.selectAnchor=0;
    const bool dismiss=live&&!marqueeOwn&&ui.In().rclick&&(v.selectMode||!v.selectedCards.empty());
    if(dismiss){v.selectedCards.clear();v.selectMode=false;v.selectAnchor=0;ui.Wake();}
    const bool cardLive=live&&!marqueeOwn&&!dismiss;
    c.PushClip(view);
    float y = view.top - off;
    uint64_t target = 0;
    bool alive = true;
    auto section = [&](const std::vector<size_t>& list, const wchar_t* label) {
        if (heads && !list.empty()) {
            if (y + kHeadH > view.top) c.TextSp(label, Rect(view.left + 4, y + 4, 160, 14), Weight::Medium, 10, t.textLow, 1.4f);
            y += kHeadH;
        }
        const auto visible = cove::shelfgrid::VisibleItems(list.size(), static_cast<size_t>(cols), y, ch, kGap, view.top, view.bottom);
        for (size_t k = visible.first; k < visible.end && alive; ++k) {
            D2D1_RECT_F r = Rect(view.left + (k % cols) * (cw + kGap), y + (k / cols) * (ch + kGap), cw, ch);
            if (r.bottom < view.top || r.top > view.bottom) continue; // out of view: not drawn, not asked for its preview
            if (list[k] < items.size()) alive = Slot(p, r, view, items[list[k]], cardLive, target);
        }
        y += rows(list.size()) * (ch + kGap);
    };
    section(v.pinned, L"PINNED");
    if (alive) section(v.recent, L"RECENT");
    DrawMarquee(p,v.marquee);
    c.PopClip();
    sheet::Fades(ui,t,"sh.scroll",view,off,content);
    ui.Block(blocked);
    if (!alive || marqueeOwn || dismiss || v.carrySlot >= 0) return; // one went: the rest moves up next frame; a file carried out of the open stack is the preview's
    if (v.carry && ui.In().released) { // let go inside the panel: onto a card it stacks, anywhere else nothing happens
        if(target){
            if(m.shelf.Merge(v.carry,target)){
                v.focusCard=target;v.revealFocus=true;
                const auto* stack=m.shelf.Find(target);
                Toast(v,ui.Now(),stack?L"Stacked "+std::to_wstring(stack->files.size())+L" files · click to open":L"Stacked");
            }else Toast(v,ui.Now(),L"Different collection, stack limit or notes; both kept");
        }
        v.carry = 0;
    } else if (v.carry && ui.In().down && !Inside(Inset(p.area, -kOutSlack, -kOutSlack), ui.In().mouse)) {
        m.shelfDrag = v.carry; // out of the panel: the shell's drag takes over, after this frame
        m.shelfPicks.clear();
        v.carry = 0;
    }
}

std::wstring CollectionName(Model& m,uint32_t id){
    if(id==sys::shelfmeta::kAll)return L"All collections";
    if(const auto* c=m.shelf.FindCollection(id))return c->name;
    return L"Unfiled";
}
std::wstring SourceName(const std::wstring& source){
    return source.empty()?L"All apps":source==L"\x1f"?L"Unknown source":sys::shelfmeta::SourceLabel(source);
}
void ResetScope(View& v){v.scroll=0;v.scopeScrollReset=true;v.focusCard=0;v.revealFocus=false;v.libraryPanel=0;v.confirmCollection=0;v.moveCard=0;v.moveError=false;v.selectedCards.clear();v.marquee.End();v.selectAnchor=0;v.selectMode=false;}
void OpenLibrary(View& v,int which){v.libraryPanel=which;v.libraryScroll=0;v.confirmCollection=0;v.moveError=false;}
void BeginCollectionName(Model& m,uint32_t id){
    m.shelfField=Model::kShelfCollection;m.shelfCollectionFor=id;
    if(const auto* c=m.shelf.FindCollection(id))m.shelfEdit=c->name;else m.shelfEdit.clear();
}
void ScopeBar(PageCtx& p,D2D1_RECT_F r,bool live,const std::wstring& summary){
    auto& ui=p.ui;auto& c=ui.C();auto& v=V();auto& m=p.m;const auto& t=p.shell;
    if(v.selectMode||!v.selectedCards.empty()){
        const auto count=v.selectedCards.size();
        const bool any=std::any_of(v.selectedCards.begin(),v.selectedCards.end(),[&](uint64_t id){const auto* card=m.shelf.Find(id);return card&&!card->pinned;});
        const auto action=Rect(r.right-102,r.top,102,Height(r));
        c.Text(count?std::to_wstring(count)+L" selected":L"Drag across cards",{r.left+5,r.top,action.left-6,r.bottom},Weight::Medium,12,t.accentHi);
        if(sheet::Act(ui,t,Ui::Id("sh.selection.pin"),action,any?(v.history?L"Keep selected":L"Pin selected"):count?L"Already pinned":L"0 selected",any,false,live&&any&&!v.marquee.active)){
            size_t pinned=0;
            for(auto id:v.selectedCards)if(const auto* card=m.shelf.Find(id);card&&!card->pinned&&MatchesScope(*card,v)&&Matches(*card,v.filter,m.shelfQuery)){
                m.shelf.Pin(id,true);++pinned;
            }
            v.selectedCards.clear();v.selectAnchor=0;Toast(v,ui.Now(),std::to_wstring(pinned)+L" pinned");ui.Wake();
        }
        if(live&&any&&!v.marquee.active)ui.Name(v.history?L"Keep selected clipboard cards":L"Pin selected cards");
        return;
    }
    auto cLabel=CollectionName(m,v.collection)+L"  ▾",sLabel=SourceName(v.sourceFilter)+L"  ▾";
    const float collectionW=(std::min)(168.f,Width(r)*.39f);
    auto cr=Rect(r.left,r.top,collectionW,Height(r));
    const float sourceX=v.history?r.left:cr.right+5.f;
    const float sourceW=cove::layout::ScopeWidth(c.Measure(sLabel,Weight::Medium,12),r.right-sourceX-42.f);
    auto sr=Rect(sourceX,r.top,sourceW,Height(r));
    if(!v.history){
        if(sheet::Act(ui,t,Ui::Id("sh.scope.collection"),cr,cLabel.c_str(),v.collection!=sys::shelfmeta::kAll,false,live))OpenLibrary(v,1);
        if(live)ui.Name(L"Filter or manage collections",CollectionName(m,v.collection));
    }
    if(sheet::Act(ui,t,Ui::Id("sh.scope.source"),sr,sLabel.c_str(),!v.sourceFilter.empty(),false,live))OpenLibrary(v,3);
    if(live)ui.Name(L"Filter by source app",SourceName(v.sourceFilter));
    c.Text(summary,{sr.right+6,r.top,r.right,r.bottom},Weight::Medium,11,t.textDim,Align::Right);
}
void LibraryPanel(PageCtx& p,const D2D1_RECT_F& a){
    auto& v=V();auto& m=p.m;auto& ui=p.ui;auto& c=ui.C();const auto& t=p.shell;
    if(!v.libraryPanel)return;
    const bool moving=v.libraryPanel==2, apps=v.libraryPanel==3, editing=m.shelfField==Model::kShelfCollection;
    const auto* movingItem=moving?m.shelf.Find(v.moveCard):nullptr;
    const bool missing=moving&&!movingItem;
    Color bg=t.bg.Mix(t.cardHi,.24f);bg.a=1;
    c.Fill(a,12,bg);c.Stroke(a,12,t.hairTop,1);
    auto inner=Inset(a,10,8);
    const bool manage=!apps&&!moving;
    c.Text(apps?L"Copied from":moving?L"Move to collection":L"Collections",
           Rect(inner.left,inner.top,Width(inner)-(manage?136:68),27),Weight::Semi,15,t.text);
    if(sheet::Act(ui,t,Ui::Id("sh.lib.done"),Rect(inner.right-62,inner.top,62,26),L"Done",false,false,!editing)){v.libraryPanel=0;v.confirmCollection=0;v.moveCard=0;v.moveError=false;return;}
    if(!editing)ui.Name(L"Close Shelf library");
    if(!apps&&!moving&&sheet::Act(ui,t,Ui::Id("sh.lib.add"),Rect(inner.right-130,inner.top,62,26),L"+ New",true,false,!editing)){
        BeginCollectionName(m,0);return;
    }
    if(manage&&!editing)ui.Name(L"New collection");
    auto description=Rect(inner.left,inner.top+30,Width(inner),22);
    c.Text(editing?L"Name your collection":apps?L"Source app only, when available.":missing?L"Card unavailable. Choose Done.":moving&&v.moveError?L"Could not move. Choose another collection.":moving?L"Choose where to keep this card. Original files stay in place.":
        L"Choose a collection or edit it below.",description,Weight::Regular,11,missing||v.moveError?sheet::kDanger:t.textDim);
    if(editing){
        auto bar=Rect(inner.left,inner.top+56,Width(inner),44);
        c.Fill(bar,9,t.track);c.Stroke(bar,9,t.accent,1.2f);
        auto text=Rect(bar.left+10,bar.top,Width(bar)-140,Height(bar));
        const auto id=Ui::Id("sh.lib.name");ui.Button(id,text);ui.MarkText(id);ui.Name(L"Collection name");
        cove::text_entry::Draw(ui,t,id,text,m.shelfEdit,m.EditFor(Model::kTextShelfEdit),!m.textFocusSuspended,L"Collection name",Weight::Medium,13);
        const auto cleaned=sys::shelfmeta::Clean(m.shelfEdit,sys::shelfmeta::kCollectionNameMax);
        const bool valid=sys::shelfmeta::ValidName(m.shelf.Collections(),cleaned,m.shelfCollectionFor)&&
            (m.shelfCollectionFor||m.shelf.Collections().size()<sys::shelfmeta::kCollectionsMax);
        c.Text(valid?L"Press Enter to save":L"Choose a unique name (up to 40 characters).",Rect(inner.left+4,bar.bottom+5,Width(inner)-8,20),Weight::Regular,11,valid?t.textDim:sheet::kDanger);
        ui.KeepAlive();
        if(sheet::Act(ui,t,Ui::Id("sh.lib.save"),Rect(bar.right-126,bar.top+7,58,30),L"Save",true,false,valid)){m.CommitShelfNote();return;}
        if(sheet::Act(ui,t,Ui::Id("sh.lib.cancel"),Rect(bar.right-66,bar.top+7,58,30),L"Cancel",false,false,true)){
            m.shelfEdit.clear();m.shelfCollectionFor=0;m.shelfField=Model::kShelfNone;
        }
        return;
    }
    auto view=D2D1_RECT_F{inner.left,inner.top+56,inner.right,inner.bottom-5};
    constexpr float rowH=40,gap=5;
    const bool stacked=manage && Width(view)<460;
    const float customH=stacked?70.f:rowH;
    struct Row{uint32_t id;std::wstring label;bool pinned;};
    std::vector<Row> rows;
    if(apps){
        rows.push_back({0,L"",false});
        std::unordered_set<std::wstring> seen;
        for(const auto& it:m.shelf.Items())if(!it.QuickNote()&&it.InHistory()==v.history&&!it.sourceApp.empty()&&seen.insert(sys::shelfmeta::Lower(it.sourceApp)).second)
            rows.push_back({static_cast<uint32_t>(rows.size()),it.sourceApp,false});
        if(std::any_of(m.shelf.Items().begin(),m.shelf.Items().end(),[&](const auto& it){return !it.QuickNote()&&it.InHistory()==v.history&&it.sourceApp.empty();}))rows.push_back({static_cast<uint32_t>(rows.size()),L"\x1f",false});
    }else{
        if(!moving)rows.push_back({sys::shelfmeta::kAll,L"All collections",false});
        rows.push_back({0,L"Unfiled",false});
        // Maintain a deterministic pinned group and user-controlled ordering.
        for(bool pinned:{true,false})for(const auto& col:m.shelf.Collections())if(col.pinned==pinned)rows.push_back({col.id,col.name,col.pinned});
    }
    // Only editable rows need the second line. Keep the rail outside all
    // row hit areas, including the remove confirmation.
    const auto rowTop=[&](size_t index) {
        const size_t plain=manage?std::min(index,size_t{2}):index;
        return static_cast<float>(plain)*(rowH+gap)+static_cast<float>(index-plain)*(customH+gap);
    };
    const float content=rows.empty()?0.f:rowTop(rows.size())-gap;
    const bool overflow=content>Height(view);
    if(overflow)view.bottom-=38;
    const float rowWidth=Width(view)-(overflow?15.f:0.f);
    float off=sheet::Scroll(ui,"sh.lib.scroll",v.libraryScroll,view,content,true);
    size_t firstVisible=rows.size(), lastVisible=0;
    c.PushClip(view);
    bool changed=false;
    for(size_t i=0;i<rows.size()&&!changed;++i){
        const auto& row=rows[i];
        const bool custom=manage && i>=2;
        auto rr=Rect(view.left,view.top+rowTop(i)-off,rowWidth,custom?customH:rowH);
        if(rr.bottom<view.top||rr.top>view.bottom)continue;
        const bool visible=rr.top>=view.top&&rr.bottom<=view.bottom;
        bool selected=apps?sys::shelfmeta::Lower(v.sourceFilter)==sys::shelfmeta::Lower(row.label):moving?(movingItem&&movingItem->collection==row.id):v.collection==row.id;
        if(visible){firstVisible=std::min(firstVisible,i);lastVisible=i;}
        const bool twoLines=custom && stacked;
        const float controlW=twoLines?std::min(300.f,Width(rr)-12):268.f;
        const float labelH=twoLines?32.f:rowH;
        auto nameRect=Rect(rr.left,rr.top,Width(rr)-(custom&&!twoLines?controlW+8:0),labelH);
        const D2D1_RECT_F clipped{nameRect.left,(std::max)(nameRect.top,view.top),nameRect.right,(std::min)(nameRect.bottom,view.bottom)};
        const bool actionable=!missing&&(visible||(!manage&&Height(clipped)>=18.f));
        auto hit=actionable?ui.Button(Ui::Id("sh.lib.row",static_cast<int>(row.id)),clipped):Ui::Hit{};
        if(actionable){
            ui.Name(apps?SourceName(row.label):row.label);
            ui.Mark(Ui::Role::Toggle,selected);
        }
        c.Fill(rr,8,selected?t.accent.Alpha(hit.hover?.23f:.14f):t.card.Mix(t.cardHi,hit.hover?.5f:0.f));
        if(selected)c.Stroke(rr,8,t.accent.Alpha(.85f),1);
        auto label=apps?SourceName(row.label):row.label;
        if(row.pinned)PinMark(c,{rr.left+13,rr.top+labelH/2},11,t.accentHi);
        const bool sourceIcon=apps;
        if(sourceIcon&&Height(clipped)>=18.f){
            if(row.label.empty())c.Icon(glyph::Window,{rr.left+18,rr.top+labelH/2},19,t.textDim);
            else DrawSourceIcon(c,m,row.label==L"\x1f"?L"":row.label,{rr.left+18,rr.top+labelH/2},20,t.textDim);
        }
        const float leading=sourceIcon?34.f:row.pinned?27.f:10.f;
        c.Text(label,Rect(rr.left+leading,rr.top,(std::max)(0.f,Width(nameRect)-leading-8),labelH),Weight::Medium,12,t.text);
        if(hit.clicked){
            if(apps)v.sourceFilter=row.label;
            else if(moving){
                const auto moved=v.moveCard;
                if(!m.shelf.AssignCollection(moved,row.id)){
                    v.moveError=true;ui.Wake();continue;
                }
                const auto* card=m.shelf.Find(moved);
                v.history=card&&card->InHistory(); // a filed clip belongs to Saved, unfiled may return to history
                v.collection=v.history?sys::shelfmeta::kAll:row.id;v.sourceFilter.clear();v.filter=0;m.shelfQuery.clear();
                m.shelfField=Model::kShelfNone;
                ResetScope(v);Refilter(v,m);
                v.focusCard=moved;v.revealFocus=true;
                ui.Unfocus();ui.Snap(Ui::Id("sh.scroll"),0.f);
                Toast(v,ui.Now(),L"Moved to "+row.label);
                changed=true;continue;
            }else v.collection=row.id;
            ResetScope(v);changed=true;continue;
        }
        if(!custom)continue;
        const int key=static_cast<int>(row.id);
        const float actionY=rr.bottom-(twoLines?36.f:35.f);
        auto action=[&](const char* id,float left,float width,const wchar_t* caption,const wchar_t* name){
            auto pressed=sheet::Act(ui,t,Ui::Id(id,key),Rect(left,actionY,width,30),caption,false,false,visible);
            if(visible)ui.Name(std::wstring(name)+L" "+row.label);
            return pressed;
        };
        float x=twoLines?rr.left+6:rr.right-controlW-6;
        if(v.confirmCollection==row.id){
            c.Text(L"Cards stay",Rect(x,actionY,80,30),Weight::Medium,11,t.textDim);
            if(action("sh.lib.remove.yes",rr.right-144,70,L"Remove",L"Remove and keep cards from")){
                if(m.shelf.RemoveCollection(row.id)){if(v.collection==row.id)v.collection=0;Toast(v,ui.Now(),L"Collection removed; cards kept");}
                v.confirmCollection=0;changed=true;
            }else if(action("sh.lib.remove.no",rr.right-68,62,L"Cancel",L"Cancel removal of"))v.confirmCollection=0;
            continue;
        }
        const float moveW=controlW<228?28.f:32.f,renameW=controlW<228?54.f:64.f;
        const float pinW=controlW<228?44.f:52.f,removeW=controlW-pinW-2*moveW-renameW-16;
        if(action("sh.lib.pin",x,pinW,row.pinned?L"Unpin":L"Pin",row.pinned?L"Unpin":L"Pin")){m.shelf.PinCollection(row.id,!row.pinned);changed=true;}
        x+=pinW+4;
        if(action("sh.lib.up",x,moveW,L"↑",L"Move up")){m.shelf.ReorderCollection(row.id,-1);changed=true;}
        x+=moveW+4;
        if(action("sh.lib.down",x,moveW,L"↓",L"Move down")){m.shelf.ReorderCollection(row.id,1);changed=true;}
        x+=moveW+4;
        if(action("sh.lib.rename",x,renameW,L"Rename",L"Rename collection")){BeginCollectionName(m,row.id);changed=true;}
        x+=renameW+4;
        if(action("sh.lib.remove",x,removeW,removeW>=64?L"Remove":L"×",L"Remove collection"))v.confirmCollection=row.id;
    }
    c.PopClip();sheet::Fades(ui,t,"sh.lib.scroll",view,off,content);
    if(overflow && firstVisible<rows.size()){
        // Tab reaches both page controls even when clipped rows cannot accept clicks.
        const float y=view.bottom+8;
        auto jump=[&](size_t index){
            v.libraryScroll=std::clamp(rowTop(index),0.f,content-Height(view));
            ui.Snap(Ui::Id("sh.lib.scroll"),v.libraryScroll);
            ui.FocusOn(Ui::Id("sh.lib.row",static_cast<int>(rows[index].id)));
            ui.Wake();
        };
        if(firstVisible>0){
            if(sheet::Act(ui,t,Ui::Id("sh.lib.prev"),Rect(view.left,y,76,30),L"Previous",false,false,true)){
                size_t index=firstVisible-1;
                while(index && rowTop(firstVisible)-rowTop(index-1)-gap<=Height(view))--index;
                jump(index);
            }
            ui.Name(L"Show previous rows");
        }
        if(lastVisible+1<rows.size()){
            if(sheet::Act(ui,t,Ui::Id("sh.lib.next"),Rect(view.right-76,y,76,30),L"Next",false,false,true))
                jump(lastVisible+1);
            ui.Name(L"Show next rows");
        }
        c.Text(std::to_wstring(firstVisible+1)+L"–"+std::to_wstring(lastVisible+1)+L" of "+std::to_wstring(rows.size()),
               Rect(view.left+80,y,Width(view)-160,30),Weight::Regular,11,t.textDim,Align::Center);
    }
}

void Ghost(PageCtx& p) { // the carried card, small, under the mouse
    View& v = V();
    const sys::ShelfItem* it = v.carry ? p.m.shelf.Find(v.carry) : nullptr;
    if (!it) return;
    bool file = v.carrySlot >= 0 && (size_t)v.carrySlot < it->files.size(); // one file out of an open stack
    Canvas& c = p.ui.C();
    const Theme& t = p.shell;
    D2D1_POINT_2F ms = p.ui.In().mouse;
    D2D1_RECT_F g = Rect(ms.x - kGhostW / 2, ms.y - kGhostH - 6, kGhostW, kGhostH);
    c.Fill(Inset(g, -2, -2), kGhostH / 2 + 2, Color{0, 0, 0, 0.18f});
    c.Fill(g, kGhostH / 2, t.cardHi.Mix(t.accent, 0.18f));
    c.Stroke(g, kGhostH / 2, t.accent.Alpha(0.7f), 1);
    c.Icon(file ? (it->kind == sys::ShelfKind::Image ? glyph::Image : glyph::File) : KindGlyph(*it), {g.left + 20, (g.top + g.bottom) / 2}, 17, t.accentHi);
    c.Text(file ? it->files[(size_t)v.carrySlot].name : it->Name(), Rect(g.left + 36, g.top, kGhostW - 48, kGhostH), Weight::Medium, 12, t.text);
    p.ui.Wake();
}

// All incoming drops have one destination. The pointer pulls the target toward
// itself without moving the hit area or covering a destructive secondary action.
void DropTarget(PageCtx& p, D2D1_RECT_F area, const anim::ShelfMotion& motion, bool accepted, float successMs) {
    auto& ui = p.ui;
    auto& c = ui.C();
    auto& t = p.shell;
    auto& m = p.m;
    const bool still = m.reduceMotion || m.coveMotion == 2 || m.HighContrast();
    float cx = (area.left + area.right) / 2, cy = (area.top + area.bottom) / 2;
    float dx = still || m.dropX < 0 ? 0 : std::clamp((m.dropX - cx) * .18f, -42.f, 42.f);
    float dy = still || m.dropY < 0 ? 0 : std::clamp((m.dropY - cy) * .17f, -16.f, 16.f);
    float x = cx + (still ? 0 : ui.Smooth(Ui::Id("sh.pull.x"), dx, 18));
    float y = cy + (still ? 0 : ui.Smooth(Ui::Id("sh.pull.y"), dy, 18));
    float lift = still ? 0 : std::min(1.f, (std::abs(dx) + std::abs(dy)) / 48);
    // The visual zone grows from the island-facing top, without changing
    // the registered destination or introducing a second window.
    auto zone = Inset(area, 4 + 8 * (1 - lift), 4 + 6 * (1 - lift));
    const float trim=(1-motion.enter)*Width(zone)*.17f;
    zone.left+=trim;zone.right-=trim;
    zone.bottom=zone.top+Height(zone)*(.52f+.48f*motion.enter);
    y=std::clamp(y,zone.top+std::min(70.f,Height(zone)*.5f),zone.bottom-std::min(70.f,Height(zone)*.5f));
    c.PushClip(area);
    const bool layered=motion.alpha<.999f;
    if(layered)c.Target()->PushLayer(D2D1::LayerParameters(area,nullptr,D2D1_ANTIALIAS_MODE_PER_PRIMITIVE,D2D1::IdentityMatrix(),motion.alpha),nullptr);
    // An opaque backing keeps old cards from showing through the active drop zone.
    c.Fill(area,12,t.bg);
    c.Fill(zone, 24, t.card.Mix(t.accent, .06f));
    if (!m.HighContrast()) {
        c.PushClip(Inset(zone, 14, 12));
        c.Glow({x, y}, Width(zone) * .45f, Height(zone) * .45f, t.accent.Alpha(.17f));
        c.PopClip();
    }
    c.Stroke(zone, 24, t.accentHi.Alpha(.78f), 1.5f);
    // A one-shot inward ripple acknowledges a droppable object without
    // animating the hit area or holding the renderer awake indefinitely.
    if(!still&&!accepted&&m.shelfDropAt){
        const float u=std::clamp(static_cast<float>(GetTickCount64()-m.shelfDropAt)/760.f,0.f,1.f);
        if(u<1){
            c.PushClip(zone);
            for(int i=0;i<3;++i){
                float phase=std::clamp(u*1.4f-i*.14f,0.f,1.f);
                float radius=30+50*(1-phase)*(1-phase);
                float alpha=std::sin(phase*3.14159265f)*.45f;
                if(alpha>.01f)c.Arc({x,y-29},radius,0,6.2831853f,t.accentHi.Alpha(alpha),1.5f);
            }
            c.PopClip();ui.Wake();
        }
    }
    c.Dot({x, y - 29}, 28 + 3 * lift, t.accent);
    const float blend=motion.success;
    c.Icon(glyph::Drop, {x, y - 29}, 28, t.onAccent.Alpha(1-blend));
    if(accepted){
        c.Icon(glyph::Check,{x,y-29},28,t.onAccent.Alpha(blend));
        const float u=anim::Clamp01(successMs/480.f);
        c.Ring({x,y-29},30.f+35.f*anim::SoftStep(u),t.accentHi.Alpha(std::sin(u*3.14159265f)*.70f),1.5f);
    }
    c.Text(L"Release to add to Shelf", Rect(x - 130, y + 9, 260, 26), Weight::Semi, 18, t.text.Alpha(1-blend), Align::Center);
    if(accepted)c.Text(L"Added to Shelf",Rect(x-130,y+9,260,26),Weight::Semi,18,t.text.Alpha(blend),Align::Center);
    c.Text(L"Original files stay in place", Rect(x - 130, y + 37, 260, 21), Weight::Regular, 13, t.textDim, Align::Center);
    if(layered)c.Target()->PopLayer();
    c.PopClip();
}

constexpr float kJobW = 300, kJobH = 40, kJobStop = 26;

struct JobHits { // the progress pill's presses, taken before the cards under it can
    bool on = false;
    D2D1_RECT_F r{}, stop{};
    Ui::Hit x;
};

JobHits JobPress(PageCtx& p, bool take) {
    JobHits h;
    if (!p.m.fileJob.Busy() || !p.m.fileJob.Now().running) return h;
    h.on = true;
    h.r = Rect((p.area.left + p.area.right - kJobW) / 2, p.area.bottom - kJobH - 4, kJobW, kJobH);
    h.stop = Rect(h.r.right - kJobStop - 8, (h.r.top + h.r.bottom - kJobStop) / 2, kJobStop, kJobStop);
    if (!take) return h; // a menu over it takes the presses instead
    h.x = p.ui.Button(Ui::Id("sh.job.stop"), h.stop);
    p.ui.Button(Ui::Id("sh.job"), h.r); // the rest of the pill: nothing under it
    return h;
}

void JobPill(PageCtx& p, const JobHits& h) { // a copy, move, zip or convert under way: how far, and a way to stop it
    Model& m = p.m;
    if (!h.on) return;
    sys::FileJob::State s = m.fileJob.Now();
    Ui& ui = p.ui;
    Canvas& c = ui.C();
    const Theme& t = p.shell;
    constexpr float kBarH = 3, kPad = 16;
    static const wchar_t* const kVerbs[] = {L"Copying", L"Moving", L"Zipping", L"Converting"};
    float k = s.total ? (float)((double)s.bytes / (double)s.total) : 0;
    float shown = ui.Smooth(Ui::Id("sh.job.bar"), k, 10);
    const D2D1_RECT_F& r = h.r;
    c.Fill(Inset(r, -2, -2), kJobH / 2 + 2, Color{0, 0, 0, 0.18f});
    c.Fill(r, kJobH / 2, t.cardHi.Mix(t.bg, 0.2f).Alpha(1));
    c.Stroke(r, kJobH / 2, t.hairTop, 1);
    std::wstring line = kVerbs[(std::clamp)((int)s.kind, 0, 3)];
    if (s.count > 1) line += L" " + std::to_wstring((std::min)(s.files + 1, s.count)) + L" of " + std::to_wstring(s.count);
    else if (!s.now.empty()) line += L" " + s.now;
    line += L"  ·  " + std::to_wstring((int)(shown * 100 + 0.5f)) + L"%";
    c.Text(line, {r.left + kPad, r.top, h.stop.left - 6, r.bottom - kBarH}, Weight::Medium, 12, t.text);
    D2D1_RECT_F track = {r.left + kPad, r.bottom - 9, h.stop.left - 6, r.bottom - 9 + kBarH};
    c.Fill(track, kBarH / 2, t.track);
    c.Fill({track.left, track.top, track.left + (track.right - track.left) * shown, track.bottom}, kBarH / 2, t.accent);
    D2D1_POINT_2F o = {(h.stop.left + h.stop.right) / 2, (h.stop.top + h.stop.bottom) / 2};
    float hv = ui.Smooth(Ui::Id("sh.job.stop.h"), h.x.hover ? 1.0f : 0, 16);
    c.Dot(o, kJobStop / 2, sheet::kDanger.Alpha(0.22f * hv));
    c.Icon(glyph::Close, o, 14, t.textDim.Mix(sheet::kDanger, hv));
    if (h.x.clicked) m.fileJob.Cancel(); // what's done stays; a half-written file goes
    if (shown < k - 0.002f) ui.KeepAlive(); // the bar catches up between the worker's notices
}

struct ToastHits { // the word at the bottom, and undo on it while something can come back; pressed before the cards under it
    float a = 0;
    bool undo = false;
    D2D1_RECT_F r{}, btn{};
    Ui::Hit h;
};
std::wstring toastText; // kept while it fades
bool toastUndo = false;
uint64_t toastStep = 0; // the removal it last spoke of

ToastHits ToastPress(PageCtx& p, float lift, bool take) {
    View& v = V();
    Ui& ui = p.ui;
    ToastHits th;
    size_t n = p.m.shelf.Undoable();
    uint64_t step = p.m.shelf.UndoStep();
    if (step > toastStep && !p.m.shelf.UndoStack()) v.toast.clear(); // something was just removed: that's the news, not what came before
    toastStep = step;
    bool fresh = !v.toast.empty() && ui.Now() - v.toastAt <= kToastSec;
    if (fresh || n) {
        toastText = fresh ? v.toast : p.m.shelf.UndoStack() ? std::wstring(L"Stack changed") : n == 1 ? std::wstring(L"Removed") : L"Removed " + std::to_wstring(n);
        toastUndo = n > 0;
    }
    if (fresh) ui.KeepAlive(); // till its time is up; with only undo showing nothing is drawn, the shelf's timer ends it
    th.a = ui.SmoothFrom(Ui::Id("sh.toast"), fresh || n ? 1.0f : 0, 0, 14);
    if (th.a <= 0.01f || toastText.empty()) {
        th.a = 0;
        return th;
    }
    constexpr float kToastSlack = 8, kBtnIn = 4; // a box exactly the measured width trims its end
    float undoW = toastUndo ? kUndoW + kBtnIn : 0;
    float w = (std::min)(ui.C().Measure(toastText, Weight::Medium, 12) + 40 + kToastSlack + undoW, Width(p.area)); // a long reason is cut, not spilled
    th.r = Rect((p.area.left + p.area.right - w) / 2, p.area.bottom - kToastH - 10 - lift, w, kToastH);
    th.btn = {th.r.right - undoW, th.r.top + kBtnIn, th.r.right - kBtnIn, th.r.bottom - kBtnIn};
    th.undo = toastUndo;
    if (!take || !n) return th;
    th.h = ui.Button(Ui::Id("sh.undo"), th.btn);
    ui.Name(L"Undo");
    return th;
}

void ToastPill(PageCtx& p, const ToastHits& th) {
    if (th.a <= 0) return;
    Canvas& c = p.ui.C();
    const Theme& t = p.shell;
    const D2D1_RECT_F& r = th.r;
    c.Fill(r, kToastH / 2, t.accent.Alpha(th.a));
    c.Icon(glyph::Check, {r.left + 18, (r.top + r.bottom) / 2}, 15, t.onAccent.Alpha(th.a), true);
    c.Text(toastText, {r.left + 30, r.top, th.undo ? th.btn.left - 4 : r.right - 10, r.bottom}, Weight::Medium, 12, t.onAccent.Alpha(th.a));
    if (!th.undo) return;
    float hover = p.ui.Smooth(Ui::Id("sh.undo.h"), th.h.hover ? 1.0f : 0, 16);
    c.Fill(th.btn, Height(th.btn) / 2, t.onAccent.Alpha((0.14f + 0.14f * hover) * th.a));
    c.Text(L"Undo", th.btn, Weight::Medium, 12, t.onAccent.Alpha(th.a), Align::Center);
}

bool Reach(PageCtx& p) { // ctrl+z is meant for the shelf: the mouse is on the page, or the keyboard in this app
    if (p.ui.Blocked() || p.m.shelfField == Model::kShelfNote || p.m.shelfField==Model::kShelfCollection || V().libraryPanel) return false;
    DWORD pid = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &pid);
    return pid == GetCurrentProcessId() || Inside(p.area, p.ui.In().mouse);
}

}

namespace {
std::wstring toastAsk; // from outside the frame: shown on the next one
bool shut = false; // the panel went up since the last frame
}

namespace shelfui {
bool UpdateMarquee(PageCtx& p,cove::shelfselect::Gesture& gesture,cove::shelfselect::Selection& selected,
                   const std::vector<cove::shelfselect::Tile>& tiles,const D2D1_RECT_F& view,
                   const char* control,float& scroll,float& shown,const char* scrollId,bool live,bool rail,bool selectMode,float contentHeight){
    namespace sel=cove::shelfselect;
    auto& ui=p.ui;const auto& input=ui.In();const auto box=SelectionBox(view);
    const auto id=Ui::Id(control);
    if(gesture.active&&(!live||ui.Blocked()||input.rclick||
       (!input.down&&!input.released)||!sel::SameBox(gesture.area,box))){
        gesture.Cancel(selected);ui.Wake();return true;
    }
    const sel::Point at{input.pressPos.x,input.pressPos.y};
    if(!gesture.active&&live&&!ui.Blocked()&&ui.FreePress()&&sel::CanStart(box,at,tiles,rail,selectMode,shown)){
        // Claim only true empty grid space; a card or rail keeps its existing
        // drag/copy behavior. Freeze eased scrolling at the rendered position.
        ui.Button(id,view);ui.NoStop();ui.Name(L"Selection area");
        if(!ui.IsActive(id))return false;
        ui.Unfocus();scroll=shown;ui.Snap(Ui::Id(scrollId),shown);
        gesture.Begin(box,at,selected,(GetKeyState(VK_CONTROL)&0x8000)!=0,shown,selectMode?sel::HitTile(at,tiles,shown):0);
    }else if(gesture.active){ui.Button(id,view);ui.NoStop();ui.Name(L"Selection area");}
    if(!gesture.active)return false;
    const sel::Point mouse{input.mouse.x,input.mouse.y};
    if(input.down&&(gesture.dragging||gesture.PastThreshold(mouse,shown))){
        const auto maxScroll=(std::max)(0.f,contentHeight-Height(view));
        // The regular rail cannot take over this gesture. A wheel or sustained
        // edge hover modifies this same offset and keeps the content anchor.
        const float wheel=ui.Wheel(view);
        float next=std::clamp(shown-wheel*60.f,0.f,maxScroll);
        next=sel::EdgeScroll(box,mouse,next,maxScroll,ui.Dt());
        if(std::fabs(next-shown)>.001f){
            scroll=shown=next;ui.Snap(Ui::Id(scrollId),next);ui.NoteScroll(Ui::Id(scrollId)^0x7b8b1d31u);ui.Wake();
        }
    }
    if(gesture.Advance(mouse,selected,tiles,input.released,shown))ui.Wake();
    if(input.released){gesture.End();ui.Wake();}
    return true;
}
void DrawMarquee(PageCtx& p,const cove::shelfselect::Gesture& gesture){
    if(!gesture.active||!gesture.dragging)return;
    const auto r=gesture.VisibleRect();
    if(r.r<=r.l||r.b<=r.t)return;
    auto box=D2D1_RECT_F{r.l,r.t,r.r,r.b};
    p.ui.C().Fill(box,2,p.shell.accent.Alpha(.12f));
    p.ui.C().Stroke(box,2,p.shell.accentHi,1.5f);
}
}
void ShelfToast(const wchar_t* text) { toastAsk = text; }

bool ShelfSearchKey(Model& m,WPARAM key){
    auto& v=V();
    if(v.libraryPanel||v.preview||v.menu||v.clearMenu)return false;
    if(key=='F'&&(GetKeyState(VK_CONTROL)&0x8000)&&m.shelfField!=Model::kShelfNote&&m.shelfField!=Model::kShelfCollection){
        m.shelfField=Model::kShelfSearch;return true;
    }
    if(m.shelfField!=Model::kShelfSearch)return false;
    if(key!=VK_RETURN&&key!=VK_UP&&key!=VK_DOWN)return false;
    Refilter(v,m);
    std::vector<uint64_t> ids;
    const auto& cards=m.shelf.Items();
    for(auto i:v.pinned)if(i<cards.size())ids.push_back(cards[i].id);
    for(auto i:v.recent)if(i<cards.size())ids.push_back(cards[i].id);
    if(ids.empty())return false;
    auto at=std::find(ids.begin(),ids.end(),v.focusCard);
    if(key==VK_RETURN){
        if(at==ids.end()&&m.shelfQuery.empty())return false;
        const auto id=at==ids.end()?ids.front():*at;
        if(v.selectMode||!v.selectedCards.empty()){
            cove::shelfselect::Toggle(v.selectedCards,id);v.selectAnchor=id;m.shelfField=Model::kShelfNone;return true;
        }
        if(const auto* card=m.shelf.Find(id);card&&card->Stack()){
            v.preview=id;v.picks.assign(card->files.size(),false);v.pvScroll=0;
        }else{m.shelfPaste=id;m.shelfPasteHow=sys::Shelf::kCopy;m.shelfPicks.clear();}
        m.shelfField=Model::kShelfNone;return true;
    }
    if(at==ids.end())at=key==VK_DOWN?ids.begin():std::prev(ids.end());
    else if(key==VK_DOWN&&std::next(at)!=ids.end())++at;
    else if(key==VK_UP&&at!=ids.begin())--at;
    v.focusCard=*at;v.revealFocus=true;return true;
}

bool ShelfCancelInteraction() {
    View& v=V();
    if(v.marquee.active){v.marquee.Cancel(v.selectedCards);return true;}
    if(v.stackMarquee.active){
        cove::shelfselect::Selection restored;v.stackMarquee.Cancel(restored);
        for(size_t i=0;i<v.picks.size();++i)v.picks[i]=restored.contains(i+1);
        return true;
    }
    if(v.carry){v.carry=0;v.carrySlot=-1;v.carried=true;return true;}
    if(v.libraryPanel){v.libraryPanel=0;v.confirmCollection=0;v.moveCard=0;v.moveError=false;return true;}
    if(v.menu||v.clearMenu){v.menu=0;v.clearMenu=v.convMenu=false;return true;}
    if(v.preview){
        if(std::any_of(v.picks.begin(),v.picks.end(),[](bool x){return x;}))
            std::fill(v.picks.begin(),v.picks.end(),false);
        else if(v.stackSelectMode)v.stackSelectMode=false;
        else v.preview=0;
        return true;
    }
    if(!v.selectedCards.empty()){v.selectedCards.clear();v.selectAnchor=0;return true;}
    if(v.selectMode){v.selectMode=false;return true;}
    return false;
}

void ShelfEnter(Model& m,bool history) {
    auto& v=V();
    v.history=history;v.collection=sys::shelfmeta::kAll;v.sourceFilter.clear();v.filter=0;
    m.shelfQuery.clear();v.preview=v.menu=v.carry=0;v.clearMenu=v.convMenu=false;
    v.picks.clear();v.stackMarquee.End();v.stackSelectMode=false;
    ResetScope(v);v.seenFilter=-1;
}
void ShelfClosed() {
    View& v = V();
    v.preview=v.menu=v.carry=0;v.selectedCards.clear();v.marquee.End();v.stackMarquee.End();v.selectAnchor=0;v.selectMode=v.stackSelectMode=false;
    v.clearMenu = v.convMenu = false;
    v.carrySlot = -1;
    v.libraryPanel=0;v.confirmCollection=0;v.focusCard=0;v.moveCard=0;v.moveError=false;v.revealFocus=false;
    v.history=true;v.collection=sys::shelfmeta::kAll;v.sourceFilter.clear();v.filter=0;v.seenFilter=-1;v.scroll=0;
    shut = true;
}

void DrawShelf(PageCtx& p) {
    Ui& ui = p.ui;
    Canvas& c = ui.C();
    const Theme& t = p.shell;
    Model& m = p.m;
    View& v = V();
    const D2D1_RECT_F& a = p.area;
    const bool still=m.reduceMotion||m.coveMotion==2||m.HighContrast();
    const float entryMs=m.shelfDropAt?static_cast<float>(GetTickCount64()-m.shelfDropAt):180.f;
    float successMs=m.shelfSuccessAt?static_cast<float>(GetTickCount64()-m.shelfSuccessAt):0.f;
    if(m.shelfSuccessAt&&(successMs>=480.f||still)){m.shelfSuccessAt=0;successMs=0;m.dropX=m.dropY=-1;}
    const float cancelMs=m.shelfCancelAt?static_cast<float>(GetTickCount64()-m.shelfCancelAt):0.f;
    if(m.shelfCancelAt&&(cancelMs>=180.f||still))m.shelfCancelAt=0;
    const bool accepted=m.shelfSuccessAt!=0&&!m.shelfHot;
    const bool cancelled=m.shelfCancelAt!=0&&!m.shelfHot&&!accepted;
    const bool showDrop=m.shelfHot||accepted||cancelled;
    const auto motion=anim::ShelfDropMotion(entryMs,cancelled?cancelMs:successMs,accepted,still,cancelled);
    if(m.shelfHot||accepted){
        // Explicit drops land in Saved regardless of the previous history/filter view.
        v.selectedCards.clear();v.marquee.End();v.selectAnchor=0;v.selectMode=false;
        v.history=false;v.collection=sys::shelfmeta::kAll;v.sourceFilter.clear();v.filter=0;m.shelfQuery.clear();
        v.libraryPanel=0;v.confirmCollection=0;
        if(m.shelfField==Model::kShelfCollection){m.shelfField=Model::kShelfNone;m.shelfCollectionFor=0;m.shelfEdit.clear();}
        if(m.shelfHot&&motion.alpha>=.999f){DropTarget(p,a,motion,false,0);return;}
    }
    // During entry/success, reveal the real grid underneath the same target.
    // Block underlying controls until it has faded, while the rail stays live.
    const bool wasBlocked=ui.Blocked();
    if(showDrop)ui.Block(true);
    Tick(m);
    if (shut) shut = false, m.shelf.Purge(); // closed: what was removed is gone now
    if (std::wstring word = m.shelf.TakeNews(); !word.empty()) Toast(v, ui.Now(), word);
    if (!toastAsk.empty()) Toast(v, ui.Now(), toastAsk), toastAsk.clear();
    if (ui.Now() - v.agedAt > kAgeEvery) { // a timer does this too; the clock may have jumped past it in sleep
        v.agedAt = ui.Now();
        m.shelf.Age();
    }
    if (ui.In().pressed) v.carried = false; // a new press starts clean
    if (!ui.In().down && !ui.In().released) v.carry = 0, v.carrySlot = -1;
    if(v.preview&&!m.shelf.Find(v.preview))v.preview=0;
    if(!v.preview){v.stackSelectMode=false;v.stackMarquee.End();v.stackMarqueeOwner=0;}
    if (v.menu && !m.shelf.Find(v.menu)) v.menu = 0;
    bool noting = m.shelfField == Model::kShelfNote;
    const bool library=v.libraryPanel!=0;
    // Once open, the library owns the surface and its keyboard stops. Don't
    // register a second scrollbar or paint the obscured card grid underneath.
    if(library && !showDrop){
        const auto version=m.shelf.Version();
        LibraryPanel(p,a);
        if(!v.libraryPanel || version!=m.shelf.Version())ui.Wake();
        m.shelf.HoldUndoKey(false);
        return;
    }
    JobHits job = v.preview || noting ? JobHits{} : JobPress(p, !v.menu && !v.clearMenu && !library); // an open card or a note owns the bottom edge
    ToastHits toast = ToastPress(p, noting ? kNoteLift : v.preview ? kPreviewLift : job.on ? kJobH + 8 : 0, !v.menu && !v.clearMenu && !library);
    if (bool key = m.shelf.TakeUndoAsk(); key || toast.h.clicked) {
        if (m.shelf.Undo()) { // into a stack: its previews moved
            Forget();
            if (const sys::ShelfItem* open = m.shelf.Find(v.preview)) v.picks.assign(open->files.size(), false);
        }
        Toast(v, ui.Now(), L"Back on the shelf");
        ui.Wake();
    }
    uint64_t was = m.shelf.Version();
    bool live = !v.preview && !v.menu && !v.clearMenu && !noting && !library; // an overlay up: the grid under it is still
    const auto& items = m.shelf.Items();

    // Preview completely owns the page; avoid painting/interacting with a
    // duplicate underlying grid that can show a second contour at its edges.
    if(!v.preview||showDrop){
    // The existing Shelf tab has two exclusive views, not another storage engine.
    // Capture is opt-in and persists using the same privacy setting as Preferences.
    constexpr float gap=6.f;
    const float tabW=std::min(112.f,std::max(28.f,(Width(a)-82.f-gap)/2.f));
    const float tabStart=(a.left+a.right-2.f*tabW-gap)/2.f;
    const wchar_t* const tabs[]={L"Clipboard",L"Saved"};
    const int marks[]={glyph::Copy,glyph::Shelf};
    std::array<Ui::Hit,2> viewHits{};
    std::array<D2D1_RECT_F,2> viewBoxes{};
    int selected=-1;
    for(int i=0;i<2;++i){
        const auto r=Rect(tabStart+i*(tabW+gap),a.top,tabW,26);
        viewBoxes[i]=r;
        viewHits[i]=live?ui.Button(Ui::Id("sh.views",1-i),r):Ui::Hit{};
        if(live)ui.Name(tabs[i]);
        if(viewHits[i].clicked)selected=i;
    }
    const bool changed=selected>=0&&(selected==0)!=v.history;
    if(changed){ShelfEnter(m,selected==0);m.shelfField=Model::kShelfNone;ui.Wake();}
    for(int i=0;i<2;++i){
        const auto& r=viewBoxes[i];const auto& hit=viewHits[i];const bool on=(i==0)==v.history;
        const auto id=Ui::Id("sh.views",1-i);
        if(live)ui.MarkToggle(id,on);
        const float phase=live&&on&&!still?ui.IconPhase(id,changed&&selected==i):-1.f;
        c.Fill(r,9,on?t.accent.Alpha(.17f):hit.hover?t.cardHi:t.card);
        c.Stroke(r,9,on?t.accent:t.hairTop,1.f);
        const auto ink=on?t.accentHi:t.text;
        const float mid=(r.left+r.right)/2.f,cy=(r.top+r.bottom)/2.f;
        if(tabW>=68.f){
            const float tw=c.Measure(tabs[i],Weight::Medium,11.5f);
            const float left=mid-(tw+21.f)/2.f;
            w::MotionIcon(c,marks[i],{left+7.f,cy},14.f,ink,false,phase);
            c.Text(tabs[i],Rect(left+21.f,r.top,tw+1.f,26),Weight::Medium,11.5f,ink,Align::Center);
        }else w::MotionIcon(c,marks[i],{mid,cy},16.f,ink,false,phase);
    }
    if(v.history){
        const float actionW=std::min(110.f,std::max(0.f,a.right-(tabStart+2.f*tabW+gap)-6.f));
        const auto action=Rect(a.right-actionW,a.top,actionW,26);
        bool pressed=false;
        if(actionW>=91.f)
            pressed=sheet::Act(ui,t,Ui::Id("sh.capture"),action,m.shelfCapture?L"Pause capture":L"Enable capture",!m.shelfCapture,false,live);
        else if(actionW>=26.f){
            auto h=live?ui.Button(Ui::Id("sh.capture"),action):Ui::Hit{};
            c.Fill(action,8,h.hover?t.cardHi:t.card);
            c.Icon(m.shelfCapture?glyph::Pause:glyph::Play,{(action.left+action.right)/2.f,(action.top+action.bottom)/2.f},16,t.text);
            pressed=h.clicked;
        }
        if(live&&actionW>=26.f)ui.Name(m.shelfCapture?L"Pause clipboard history capture":L"Enable clipboard history capture",
                      m.shelfCapture?L"New copies are remembered":L"Off; new copies are not read");
        if(pressed){m.SetPref(m.shelfCapture,L"ShelfCapture",m.shelfCapture?0:1);m.SyncShelf();ui.Wake();}
    }
    const float rowTop=a.top+32.f;
    // Show search, filters and clear only when this view has cards.
    const bool empty=std::none_of(items.begin(),items.end(),[&](const auto& item){return !item.QuickNote()&&item.InHistory()==v.history;});
    constexpr float selectW=68.f;
    float buttons=empty?0:kClearW+selectW+14.f;
    // Notes on cards and the existing command/Quick Note flows remain.
    // This grid no longer competes with those by adding a second create control.
    constexpr float noteW=0.f;
    const auto noteR=Rect(a.right-buttons,rowTop,0,kRowH);
    if (empty) {
        v.selectedCards.clear();v.marquee.End();v.selectAnchor=0;v.selectMode=false;
        v.scroll=0;v.scopeScrollReset=true;ui.Snap(Ui::Id("sh.scroll"),0.f);
        Refilter(v,m);
        c.Text(m.shelf.Keep() ? L"History encrypted by Windows" : L"This session", Rect(a.left + 5, rowTop, Width(a) - noteW - 15, kRowH), Weight::Medium, 13, t.textDim);
        ScopeBar(p,Rect(a.left,rowTop+kRowH+5,Width(a),26),live,L"0 cards");
        auto grid = D2D1_RECT_F{a.left, rowTop + kRowH + 36, a.right, a.bottom - (noting ? kNoteLift : 0)};
        c.Fill(grid,12,Recessed(t,t.bg));
        if(theme::Contrast())c.Stroke(Inset(grid,1,1),12,t.hairTop,1.f);
        sheet::Empty(c,t,grid,glyph::Shelf,
            v.history?L"No copied items yet":L"Drop files, links or text here",
            v.history?(m.shelfCapture?L"New copies will appear here":L"Capture is off; enable it above"):L"Original files stay in place");
    } else {
        const auto measured=MeasureFilters();
        const float wideNeed = kSearchW + 20 + cove::ShelfChipRowWidth(measured) + buttons + noteW;
        bool oneRow = Width(a) >= wideNeed;
        auto search = Rect(a.left, rowTop, oneRow ? kSearchW : noteR.left - 10 - a.left, kRowH);
        auto clearR=Rect(a.right-kClearW,rowTop+(kRowH-28)/2,kClearW,28);
        auto selectR=Rect(clearR.left-selectW-6,clearR.top,selectW,28);
        auto chips = oneRow ? D2D1_RECT_F{search.right + 10, rowTop + (kRowH - kChipH) / 2, noteR.left - 10, rowTop + (kRowH + kChipH) / 2}
                            : Rect(a.left, rowTop + kRowH + 8, Width(a), kChipH);
        const auto chipLayout=cove::PlaceShelfChips(measured,Width(chips));
        chips.bottom=chips.top+chipLayout.height;
        SearchField(p, search, live);
        if(sheet::Act(ui,t,Ui::Id("sh.select.mode"),selectR,v.selectMode?L"Done":L"Select",v.selectMode,false,live&&!v.marquee.active)){
            v.selectMode=!v.selectMode;
            if(!v.selectMode){v.selectedCards.clear();v.selectAnchor=0;}
            m.shelfField=Model::kShelfNone;ui.Wake();
        }
        if(live&&!v.marquee.active){ui.Name(v.selectMode?L"Finish card selection":L"Select cards by dragging");ui.Mark(Ui::Role::Toggle,v.selectMode);}
        if(v.selectMode||!v.selectedCards.empty()){
            if(sheet::Act(ui,t,Ui::Id("sh.selection.clear"),clearR,L"Deselect",false,false,live&&!v.selectedCards.empty()&&!v.marquee.active)){
                v.selectedCards.clear();v.selectAnchor=0;ui.Wake();
            }
            if(live&&!v.selectedCards.empty()&&!v.marquee.active)ui.Name(L"Deselect all cards");
        }else if (sheet::Act(ui, t, Ui::Id("sh.clear"), clearR, L"Clear", false, false, live)) {
            v.clearMenu = true;
            v.menuSince = ui.Now();v.menuScroll=0;ui.Snap(Ui::Id("sh.menu.scroll"),0.f);
            v.menu = 0;
            v.menuAt = {clearR.right, clearR.bottom + 4};
        }
        Filters(p,chips,chipLayout,live);
        Refilter(v, m);
        // Counts are read from in-memory cards, never synchronously from disk.
        const size_t shown=v.pinned.size()+v.recent.size();
        const auto summary=std::to_wstring(shown)+(shown==1?L" card":L" cards"); // count never becomes a hover/selected-filter label
        const float headerBottom=std::max(noteR.bottom,chips.bottom);
        ScopeBar(p,Rect(a.left,headerBottom+5,Width(a),26),live,summary);
        auto grid = D2D1_RECT_F{a.left, headerBottom+36, a.right, a.bottom};
        if (v.pinned.empty() && v.recent.empty())
            sheet::Empty(c, t, grid, kSearchGlyph, L"Nothing matches", m.shelfQuery.empty() ? L"Nothing of this kind yet" : L"Try another word, or All");
        else Grid(p, grid, live);
    }
    }
    if (v.preview) Preview(p, a, !v.menu && !v.clearMenu && !noting);
    Ghost(p); // over the open card too: a file carried out of it
    JobPill(p, job); // under the menus
    ToastPill(p, toast);
    if (v.menu || v.clearMenu) Menu(p, a);
    if (noting) NoteBar(p, a);
    if(v.libraryPanel){LibraryPanel(p,a);ui.Wake();}
    if (m.shelf.Version() != was) ui.Wake(); // one went: the next frame offers it back
    m.shelf.HoldUndoKey(m.shelf.Undoable() && Reach(p));
    if(showDrop){
        ui.Block(wasBlocked);
        DropTarget(p,a,motion,accepted,successMs);
        ui.Wake();
    }
}
