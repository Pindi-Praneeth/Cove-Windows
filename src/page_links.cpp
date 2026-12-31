// Native Cove shortcut grid. The UI never visits a site until its tile is invoked.
#include "pages.h"
#include "page_sheet.h"
#include "glyphs.h"
#include "launch_links.h"
#include "launch_icon_art.h"
#include "launch_ai_marks.h"
#include "shelf_ui.h"
#include "text_entry.h"
#include <cwctype>

namespace {
using R=D2D1_RECT_F;
using M=Model;
void Focus(PageCtx& p,int kind) {
    auto& m=p.m;
    if(m.field==M::kFieldLinkName)m.launchDraft.name=m.fieldEdit;
    if(m.field==M::kFieldLinkUrl)m.launchDraft.url=m.fieldEdit;
    m.field=kind;m.ResetTextEdit();m.textFocusSuspended=false;
    m.fieldEdit=kind==M::kFieldLinkName?m.launchDraft.name:m.launchDraft.url;
    p.ui.Wake();
}
void BeginEdit(PageCtx& p,int index) {
    auto& m=p.m;
    m.launchDrag.Reset();
    m.launchIconPickRequested=m.launchIconError=false;++m.launchEditSession;
    m.launchEditing=true;m.launchSaveFailed=false;
    m.launchEditIndex=index;
    m.launchDraft=index<0?cove::launch::Link{}:m.launchLinks[static_cast<size_t>(index)];
    m.field=M::kFieldNone;
    Focus(p,M::kFieldLinkName);
}
bool Button(PageCtx& p,const char* key,R r,const wchar_t* label,bool primary=false,bool enabled=true) {
    if(!enabled){
        p.ui.C().Text(label,r,Weight::Medium,12,p.shell.textDim.Alpha(.58f),Align::Center);
        return false;
    }
    const bool clicked=sheet::Act(p.ui,p.shell,Ui::Id(key),r,label,primary,false,true);
    p.ui.Name(label);
    return clicked;
}
void LinkMark(Canvas& c,const Theme& t,R mark,std::wstring_view name,const std::wstring& host,const std::wstring& icon) {
    if(auto* custom=cove::launch::art::Bitmap(c,icon)){c.Image(custom,mark,6.f);return;}
    // Auto marks are exact verified host identities. A user-selected initials,
    // globe or local image never gets overridden by a bundled mark.
    if(const auto* token=cove::launch::BundledAiMark(host,icon))
        if(auto* markImage=cove::launch::art::Bitmap(c,*token)){
            const bool plate=theme::Luma(t.card)<.2f&&cove::launch::OwnerAiNeedsPlate(host,icon);
            if(plate){c.Fill(mark,7,Color::Rgb(0xF2F2F2));c.Image(markImage,Inset(mark,3.f,3.f),0.f);}
            else c.Image(markImage,mark,0.f);
            return;
        }
    const float cy=(mark.top+mark.bottom)/2,center=(mark.left+mark.right)/2;
    const auto site=sys::shelfmeta::SiteForHost(sys::shelfmeta::LowerOrigin(host));
    if(icon!=L"i"&&icon!=L"g"&&site!=sys::shelfmeta::ContentSite::Generic){
        shelfui::LinkOriginBadge(c,t,{center,cy},Width(mark),site);return;
    }
    c.Fill(mark,9,t.accent.Alpha(.15f));
    std::wstring monogram;
    for(wchar_t ch:name){
        if((ch>=L'A'&&ch<=L'Z')||(ch>=L'a'&&ch<=L'z')||(ch>=L'0'&&ch<=L'9'))
            monogram+=static_cast<wchar_t>(std::towupper(ch));
        if(monogram.size()==2)break;
    }
    if(icon==L"g"||monogram.empty())c.Icon(glyph::Web,{center,cy},16,t.accentHi);
    else c.Text(monogram,mark,Weight::Semi,12.5f,t.accentHi,Align::Center);
}
void Field(PageCtx& p,R r,int kind,const wchar_t* label,const std::wstring& saved) {
    auto& m=p.m;auto& ui=p.ui;auto& c=ui.C();const auto& t=p.shell;
    const auto id=Ui::Id("launch.field",kind);
    auto hit=ui.Button(id,r);ui.Name(label);ui.MarkText(id);
    if(hit.down||hit.clicked){
        m.textFocusSuspended=false;
        if(m.field!=kind)Focus(p,kind);
    }
    const bool on=m.field==kind;
    const auto& value=on?m.fieldEdit:saved;
    c.Fill(r,10,t.cardHi);c.Stroke(r,10,on&&!m.textFocusSuspended?t.accent:t.hairTop,1);
    const auto text=Rect(r.left+12,r.top,Width(r)-24,Height(r));
    if(on)cove::text_entry::Draw(ui,t,id,text,value,m.EditFor(kind),!m.textFocusSuspended,label);
    else c.TextOnce(value.empty()?std::wstring(label):value,text,Weight::Regular,13,value.empty()?t.textDim:t.text);
}
}
void DrawLaunchLinks(PageCtx& p) {
    auto& m=p.m;auto& ui=p.ui;auto& c=ui.C();const auto& t=p.shell;const R r=p.area;
    const bool narrow=Width(r)<440.f;
    c.Text(M::PageName(M::kPgLinks),Rect(r.left+4,r.top,Width(r)-165,28),Weight::Semi,19,t.text);
    if(m.launchEditing) {
        const R name=Rect(r.left+4,r.top+57,Width(r)-8,36);
        const R url=Rect(r.left+4,r.top+122,Width(r)-8,36);
        c.Text(L"Name",Rect(name.left,name.top-21,Width(name),18),Weight::Medium,12,t.textDim);
        Field(p,name,M::kFieldLinkName,L"Shortcut name",m.launchDraft.name);
        c.Text(L"Website",Rect(url.left,url.top-21,Width(url),18),Weight::Medium,12,t.textDim);
        Field(p,url,M::kFieldLinkUrl,L"https://example.com",m.launchDraft.url);
        const bool good=cove::launch::ValidName(m.field==M::kFieldLinkName?m.fieldEdit:m.launchDraft.name)
            &&cove::launch::ValidUrl(m.field==M::kFieldLinkUrl?m.fieldEdit:m.launchDraft.url);
        // The selected style remains draft-only until the existing Save transaction.
        const float iconY=r.top+164.f;
        const float iw=(Width(r)-8.f-15.f-34.f)/4.f;
        const auto mode=[&](int i){return Rect(r.left+38.f+static_cast<float>(i)*(iw+5.f),iconY,iw,28.f);};
        auto& icon=m.launchDraft.icon;
        const auto& editName=m.field==M::kFieldLinkName?m.fieldEdit:m.launchDraft.name;
        const auto& editUrl=m.field==M::kFieldLinkUrl?m.fieldEdit:m.launchDraft.url;
        LinkMark(c,t,Rect(r.left+4.f,iconY,28.f,28.f),editName,cove::launch::Host(editUrl),icon);
        if(Button(p,"launch.icon.auto",mode(0),L"Auto",icon.empty())){
            icon.clear();m.launchIconError=false;ui.Wake();
        }
        if(Button(p,"launch.icon.initials",mode(1),L"Initials",icon==L"i")){
            icon=L"i";m.launchIconError=false;ui.Wake();
        }
        if(Button(p,"launch.icon.globe",mode(2),L"Globe",icon==L"g")){
            icon=L"g";m.launchIconError=false;ui.Wake();
        }
        if(Button(p,"launch.icon.image",mode(3),L"Image...",!icon.empty()&&icon.front()==L'p')){
            m.launchIconPickRequested=true;ui.Wake();
        }
        const auto status=m.launchSaveFailed?L"Could not save. Try again.":
            m.launchIconError?L"Choose a local PNG or ICO (up to 2 MB, 512 px).":
            !good?L"Enter a name and an HTTPS website address":
            !icon.empty()&&icon.front()==L'p'?L"Custom icon ready - saved with this shortcut.":
            L"Icon style: automatic, initials, globe or local image.";
        c.Text(status,Rect(r.left+4,r.top+194,Width(r)-8,20),Weight::Regular,11.5f,t.textDim);
        const float y=r.top+220;
        const bool save=Button(p,"launch.save",Rect(r.right-92,y,88,30),L"Save",true,good);
        const bool cancel=Button(p,"launch.cancel",Rect(r.right-182,y,84,30),L"Cancel");
        const int i=m.launchEditIndex;
        const bool remove=i>=0&&i<static_cast<int>(m.launchLinks.size())&&
            Button(p,"launch.remove",Rect(r.left+4,y,76,30),L"Remove");
        if(save)m.CommitLaunchEdit();
        else if(cancel)m.CancelLaunchEdit();
        else if(remove){
            auto links=m.launchLinks;
            links.erase(links.begin()+i);
            if(m.SaveLaunchLinks(std::move(links),i))m.CancelLaunchEdit();
        }
        if(save||cancel||remove)ui.Wake();
        return;
    }
    const bool managing=m.launchManaging;
    auto& drag=m.launchDrag;
    if(!managing||ui.Blocked()||(drag.Pending()&&
        (!ui.IsActive(Ui::Id("launch.tile",drag.source))||(!ui.In().down&&!ui.In().released))))drag.Reset();
    const int count=static_cast<int>(m.launchLinks.size());
    const bool toggle=Button(p,"launch.manage",Rect(r.right-88,r.top,84,28),managing?L"Done":L"Edit",managing);
    const bool add=managing&&Button(p,"launch.add",Rect(r.right-164,r.top,70,28),L"+ Add",false,m.launchLinks.size()<cove::launch::kMaxLinks);
    const R view{r.left+2,r.top+(managing&&count?64.f:54.f),r.right-2,r.bottom-4};
    if(Height(view)<=1.f||Width(view)<=1.f)return;
    const int cols=Width(view)>=860?5:Width(view)>=610?4:Width(view)>=420?3:2;
    const float row=managing?54.f:56.f,gap=7.f;
    const float content=static_cast<float>((count+cols-1)/cols)*row;
    bool edit=false;
    if(managing&&count){
        const float y=r.top+34;
        const float start=r.right-65;
        edit=Button(p,"launch.edit",Rect(start,y,61,28),L"Edit",false,!drag.Pending());
        const auto position=std::to_wstring(m.launchSelected+1)+L" / "+std::to_wstring(count);
        const auto caption=m.launchSaveFailed?L"Save failed. Try again.":narrow?
            position+L"  Drag or Ctrl+Up/Down":position+L"    Drag to reorder or select and press Ctrl+Up/Down";
        c.Text(caption,Rect(r.left+4,y,start-r.left-11,28),Weight::Medium,11.5f,t.textDim);
    }else if(count){
        c.Text(L"Your shortcuts · opens in your browser",Rect(r.left+4,r.top+29,Width(r)-8,19),Weight::Regular,11.5f,t.textDim);
    }
    if(managing&&m.launchReveal&&count){
        const float top=static_cast<float>(m.launchSelected/cols)*row;
        m.launchScroll=std::clamp(m.launchScroll,(std::max)(0.f,top+row-Height(view)),(std::max)(top,top+row-Height(view)));
        ui.Snap(Ui::Id("launch.scroll"),m.launchScroll);m.launchReveal=false;
    }
    if(toggle){
        if(drag.Pending())ui.Forget();
        drag.Reset();
        m.launchManaging=!managing;m.launchSaveFailed=false;
        if(!managing&&count){
            m.launchSelected=std::clamp(static_cast<int>(m.launchScroll/row)*cols,0,count-1);
            m.launchReveal=true;
        }
        ui.Wake();
    }else if(add||edit)BeginEdit(p,edit?m.launchSelected:-1);
    if(!count){
        c.Text(L"No shortcuts yet",Rect(view.left,view.top+20,Width(view),32),Weight::Medium,15,t.text,Align::Center);
        if(Button(p,"launch.empty",Rect((view.left+view.right)/2-66,view.top+60,132,32),L"Add shortcut",true)){
            m.launchManaging=true;BeginEdit(p,-1);
        }
        return;
    }
    const float step=(Width(view)-(content>Height(view)?12.f:0.f))/static_cast<float>(cols);
    const bool changing=toggle||add||edit; // no gesture while changing edit state
    const auto& in=ui.In();
    if(drag.Pending())drag.Move(in.mouse.x,in.mouse.y);
    // Auto-scroll only during a deliberate drag, within the actual grid (not the rail).
    if(drag.moved&&in.down&&in.mouse.x>=view.left&&in.mouse.x<view.left+step*static_cast<float>(cols)
        &&in.mouse.y>=view.top&&in.mouse.y<view.bottom&&content>Height(view)){
        constexpr float edge=26.f;
        const float dir=in.mouse.y<view.top+edge?-1.f:in.mouse.y>view.bottom-edge?1.f:0.f;
        const float next=std::clamp(m.launchScroll+dir*260.f*ui.Dt(),0.f,content-Height(view));
        if(next!=m.launchScroll){
            m.launchScroll=next;ui.Snap(Ui::Id("launch.scroll"),next);ui.Wake();
        }
    }
    const float off=sheet::Scroll(ui,"launch.scroll",m.launchScroll,view,content,!drag.Pending());
    auto boxFor=[&](int i){return Rect(view.left+static_cast<float>(i%cols)*step+2.f,
        view.top+static_cast<float>(i/cols)*row-off+2.f,step-gap,row-gap);};
    int chosen=-1;
    bool hovered[cove::launch::kMaxLinks]{};
    c.PushClip(view);
    // Register fixed cell IDs. They retain mouse capture even while a preview changes
    // which shortcut is painted at a cell. No tile can launch in manage mode.
    for(int i=0;i<count;++i){
        const auto& link=m.launchLinks[static_cast<size_t>(i)];
        const R box=boxFor(i);
        const R hit{box.left,(std::max)(box.top,view.top),box.right,(std::min)(box.bottom,view.bottom)};
        if(Height(hit)<=0.f)continue;
        const auto id=Ui::Id("launch.tile",i);
        const auto h=ui.Button(id,hit);
        if(managing)ui.Mark(Ui::Role::Toggle,m.launchSelected==i);
        const auto detail=cove::launch::Host(link.url);
        ui.Name(link.name,managing?detail+L". Position "+std::to_wstring(i+1)+L". Select and press Control+Up or Down to reorder.":detail);
        hovered[static_cast<size_t>(i)]=h.hover;
        if(managing&&!changing&&in.pressed&&ui.IsActive(id)&&Inside(hit,in.pressPos)&&!drag.Pending())
            drag.Begin(i,in.pressPos.x,in.pressPos.y);
        if(h.clicked)chosen=i;
    }
    if(drag.Pending())drag.Move(in.mouse.x,in.mouse.y);
    const int to=drag.moved?cove::launch::GridSlot(in.mouse.x-view.left,in.mouse.y-view.top,
        step*static_cast<float>(cols),Height(view),step,row,off,cols,count):-1;
    const int from=drag.moved?drag.source:-1;
    // A stable insertion preview shifts intermediate tiles and highlights its destination.
    // The saved model is untouched while the mouse moves.
    for(int slot=0;slot<count;++slot){
        const int i=cove::launch::PreviewIndex(slot,from,to);
        const auto& link=m.launchLinks[static_cast<size_t>(i)];
        const R box=boxFor(slot);
        if(box.top>=view.bottom||box.bottom<=view.top)continue;
        const auto host=cove::launch::Host(link.url);
        const bool selected=managing&&(from>=0?i==from:m.launchSelected==i);
        const bool hover=!drag.moved&&hovered[static_cast<size_t>(slot)];
        const float hot=ui.Smooth(Ui::Id("launch.hover",slot),hover?1.f:0.f,19.f);
        c.Fill(box,11,selected?t.card.Mix(t.accent,.15f):t.card.Mix(t.cardHi,hot));
        c.Stroke(box,11,selected||hover?t.accent:t.hairTop,selected?1.5f:1.f);
        if(from>=0&&to==slot)c.Stroke(box,11,t.accentHi,2.f);
        const float cy=(box.top+box.bottom)/2;
        const R mark=Rect(box.left+8,cy-15,30,30);
        LinkMark(c,t,mark,link.name,host,link.icon);
        const float textX=mark.right+7;
        c.Text(link.name,Rect(textX,box.top+5,box.right-textX-5,21),Weight::Medium,12.5f,t.text);
        c.Text(host,Rect(textX,box.top+26,box.right-textX-5,17),
            Weight::Regular,10.5f,t.textDim);
    }
    c.PopClip();
    sheet::Fades(ui,t,"launch.scroll",view,off,content);
    if(drag.Pending()&&in.released){
        const bool wasDrag=drag.moved;
        const int source=drag.source;
        drag.Reset(); // consume the only release, before saving or redrawing
        if(wasDrag){
            chosen=-1;
            if(to>=0&&to!=source){
                auto links=m.launchLinks;
                cove::launch::Reorder(links,source,to);
                if(m.SaveLaunchLinks(std::move(links),to)&&ui.Focused())ui.FocusOn(Ui::Id("launch.tile",to));
            }
            ui.Wake();
        }
    }
    if(chosen>=0&&!drag.Pending()&&!changing){
        if(managing){
            m.launchSelected=chosen;m.launchSaveFailed=false;m.launchReveal=true;ui.Wake();
            if(ui.Focused())ui.FocusOn(Ui::Id("launch.tile",chosen));
        }
        else {
            const auto& url=m.launchLinks[static_cast<size_t>(chosen)].url;
            if(cove::launch::ValidUrl(url)){p.wantWebUri=url;p.wantClose=true;}
        }
    }
}
