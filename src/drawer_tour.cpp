#include <algorithm>
#include <iterator>
#include "drawer.h"
#include "cove.h"
#include "pages.h"
#include "verification.h"
namespace {
struct Step { const wchar_t* title; const wchar_t* cue; const wchar_t* shortCue; int page; };
constexpr Step kSteps[]={
 {L"Welcome aboard",L"Meet Cove, your tiny corner of Windows.",L"Welcome aboard",-1},
 {L"Now",L"Small island, big plans. Music and timers live here.",L"Now: music & timers",Model::kPgHome},
 {L"Shelf",L"Drop it like it’s hot. Drag in files or text.",L"Shelf: drag in files",Model::kPgShelf},
 {L"Find",L"Lost at sea? Find an action in seconds.",L"Find any action",Model::kPgFind},
 {L"Settings",L"Make waves your way. Customize the island.",L"Customize the island",-1},
 {L"You’re all set",L"Go make a little space for yourself.",L"You’re all set",Model::kPgHome}
};
constexpr int kStepCount=int(std::size(kSteps)),kCustomize=4;
constexpr float kBand=28.f,kButtonH=21.f,kGap=4.f;
}
bool Drawer::TourShows(int i) const{return i>=0&&i<kStepCount;}
void Drawer::TourGo(int from,int dir){
 if(!TourShows(from))return;
 if(from!=kCustomize&&tourSettingsOwned){model.CloseSettings();tourSettingsOwned=false;}
 tourStep=from;
 if(kSteps[from].page>=0&&model.HasPage(kSteps[from].page))AutoPage(kSteps[from].page);
 if(from==kCustomize&&!model.settingsOpen){model.OpenSettings();tourSettingsOwned=true;}
 ui.Snap(Ui::Id("tour.arrive"),0);
 const auto focused=ui.Focused();
 if(focused==Ui::Id("tour.next")&&from+1==kStepCount)ui.FocusOn(Ui::Id("tour.done"));
 else if((focused==Ui::Id("tour.done")&&from+1!=kStepCount)||(focused==Ui::Id("tour.back")&&from==0))ui.FocusOn(Ui::Id("tour.next"));
 (void)dir;Redraw();
}
void Drawer::TourStart(){
 tourFirst=!tourSeen&&model.tourNext;
 completion={};
 model.CloseBt();model.CloseWifi();model.CloseSettings();model.CloseCal();model.CloseMixer();
 tourSettingsOwned=false;tourSeen=true;tourClosing=false;
 if(model.tourNext)model.SetPref(model.tourNext,L"TourNext",0);
 ui.Snap(Ui::Id("tour.band"),0);TourGo(0,1);
}
void Drawer::TourEnd(){
 tourClosing=TourShows(tourStep)&&!model.InstantMotion();tourStep=-1;
 if(tourSettingsOwned){model.CloseSettings();}tourSettingsOwned=false;
 const auto focused=ui.Focused();
 if(focused==Ui::Id("tour.skip")||focused==Ui::Id("tour.back")||focused==Ui::Id("tour.next")||focused==Ui::Id("tour.done"))ui.Unfocus();
 Redraw();
}
float Drawer::TourHeight(float,float){
 if(!TourShows(tourStep)&&!tourClosing)return 0;
 const float bandGoal=TourShows(tourStep)?kBand:0.f;
 if(model.InstantMotion()){ui.Snap(Ui::Id("tour.band"),bandGoal);if(bandGoal==0)tourClosing=false;return bandGoal;}
 const float bandHeight=ui.Smooth(Ui::Id("tour.band"),bandGoal,22.f);
 if(bandGoal==0&&bandHeight<.5f){tourClosing=false;return 0;}
 return (std::clamp)(bandHeight,0.f,kBand);
}
void Drawer::DrawTour(const Theme& t,const D2D1_RECT_F& band){
 if(!TourShows(tourStep)||Width(band)<210.f||Height(band)<23.f)return;
 auto& c=*canvas;const auto& step=kSteps[tourStep];const bool first=tourStep==0,last=tourStep+1==kStepCount;
 const bool narrowBand=Width(band)<520.f;
 if(model.InstantMotion())ui.Snap(Ui::Id("tour.arrive"),1.f);
 const float arrive=model.InstantMotion()?1.f:ui.Smooth(Ui::Id("tour.arrive"),1.f,22.f);
 const float rowY=band.top+(Height(band)-kButtonH)/2;
 const float skipW=narrowBand?35.f:40.f,backW=narrowBand?24.f:40.f,nextW=narrowBand?43.f:46.f;
 const float edge=band.right-4.f,nextX=edge-nextW,backX=nextX-kGap-backW,skipX=(first?nextX:backX)-kGap-skipW;
 const float left=band.left+6.f,txtW=std::max(0.f,skipX-left-8.f);
 std::wstring prefix=std::to_wstring(tourStep+1)+L"/"+std::to_wstring(kStepCount)+L"  ·  ";
 std::wstring words=prefix+step.title+L": "+step.cue;
 if(c.Measure(words,Weight::Medium,11.5f)>txtW)words=prefix+step.shortCue;
 if(c.Measure(words,Weight::Medium,11.5f)>txtW)words=prefix+step.title;
 c.Line({band.left+4.f,band.top+.5f},{band.right-4.f,band.top+.5f},t.line,1);
 c.Text(words,Rect(left,rowY,txtW,kButtonH),Weight::Medium,11.5f,t.text.Alpha(arrive));
 const bool live=Height(band)>=26.f;int go=0;
 auto button=[&](uint32_t id,float bx,float bw,const wchar_t* label,const wchar_t* spoken,bool primary){
  auto box=Rect(bx,rowY,bw,kButtonH);Ui::Hit hit=live?ui.Button(id,box):Ui::Hit{};if(live)ui.Name(spoken);
  if(hit.hover||primary)c.Fill(box,6,primary?t.accent.Alpha(.16f):t.cardHi);
  c.Text(label,box,Weight::Medium,11.5f,primary?t.accentHi:t.textDim,Align::Center);return hit.clicked;
 };
 if(button(Ui::Id("tour.skip"),skipX,skipW,L"Skip",L"Skip tour",false))go=2;
 if(!first&&button(Ui::Id("tour.back"),backX,backW,narrowBand?L"‹":L"Back",L"Previous tour step",false))go=-1;
 if(button(Ui::Id(last?"tour.done":"tour.next"),nextX,nextW,last?L"Done":first?L"Start":L"Next",last?L"Finish tour":L"Next tour step",true))go=last?3:1;
 if(go==3){
    TourEnd();
    if(tourFirst)Celebrate(finish::Kind::Tour,GetTickCount64());
    tourFirst=false;
 }
 else if(go==2)TourEnd();else if(go)TourGo(tourStep+go,go);
}

bool Drawer::VerifyTourCoach(){
 if(!verification::Active())return false;
 const int oldReduce=model.reduceMotion,oldMotion=model.coveMotion,oldCtx=model.contextualIsland,oldSide=model.sideNav,oldNext=model.tourNext,oldPage=page;
 const auto next=Ui::Id("tour.next"),back=Ui::Id("tour.back"),skip=Ui::Id("tour.skip"),done=Ui::Id("tour.done");
 const bool oldSeen=tourSeen;bool ok=true;model.tourNext=0; // replay, never consume/write real first install state
 for(float width:{400.f,700.f,960.f})for(bool instant:{false,true}){
  model.contextualIsland=1;model.sideNav=width>=900.f?1:0;model.reduceMotion=instant?1:0;model.coveMotion=0;
  ui.Forget();ui.Unfocus();TourStart();double tick=0;
  auto frame=[&](uint32_t action=0){
   if(action)ui.Fire(action);
   ui.Begin(*canvas,Input{},.016f,tick+=.016);ui.Block(false);
   const float band=TourHeight(width-28.f,kTopRail),rail=kTopRail-band;
   const int beforeStep=tourStep;
   PageCtx top{ui,model,shellNow,shellNow,nullptr,nullptr,1,{14,0,width-14.f,rail}};
   cove::Header(top,page);
   PageCtx side{ui,model,shellNow,shellNow,nullptr,nullptr,1,{18,kTopRail+12.f,width-18.f,372-18.f}};
   if(model.SideNavigation(width))cove::SideRail(side,page);
   if(beforeStep>=0&&band>0)DrawTour(shellNow,Rect(14,rail,width-28.f,band));
   ui.DrawFocus(shellNow.accentHi,shellNow.onAccent.Alpha(1),band>0?kTopRail:-1.f);ui.End();
   int guide=0;bool find=false,gear=false;ok&=band>=0&&band<=28.05f&&rail>=29.95f;
   for(const auto& item:ui.Items()){
    const auto r=item.r;const bool coach=item.id==next||item.id==back||item.id==skip||item.id==done;
    find|=item.id==Ui::Id("cv.h",2);gear|=item.id==Ui::Id("cv.h",1);
    if(coach){++guide;ok&=r.top>=rail-.05f&&r.bottom<=kTopRail+.05f&&r.right>r.left;}
    else if(r.top<kTopRail+11.f)ok&=r.top>=-.05f&&r.bottom<=rail+.05f&&r.right>r.left;
   }
   ok&=find&&gear;
   if(beforeStep>=0&&band>=26.f)ok&=guide==(beforeStep==0?2:3);
   if(beforeStep<0)ok&=guide==0;
  };
  auto settle=[&](){for(int n=0;n<(instant?1:24);++n)frame();};
  settle();ok&=tourStep==0&&ui.Focused()==0;
  frame(next);settle();ok&=tourStep==1&&page==Model::kPgHome&&ui.Focused()==0;
  frame(next);settle();ok&=tourStep==2&&page==Model::kPgShelf;
  frame(next);settle();ok&=tourStep==3&&page==Model::kPgFind;
  frame(next);settle();ok&=tourStep==4&&model.settingsOpen&&tourSettingsOwned;
  frame(back);settle();ok&=tourStep==3&&!model.settingsOpen;
  frame(next);settle();ui.FocusOn(next);frame(next);settle();ok&=tourStep==5&&page==Model::kPgHome&&!model.settingsOpen&&ui.Focused()==done;
  frame(done);settle();ok&=tourStep<0&&!tourClosing&&ui.Focused()==0;
  TourStart();settle();frame(skip);settle();ok&=tourStep<0&&!tourClosing;
 }
 model.reduceMotion=oldReduce;model.coveMotion=oldMotion;model.contextualIsland=oldCtx;model.sideNav=oldSide;model.tourNext=oldNext;tourSeen=oldSeen;AutoPage(oldPage);ui.Forget();ui.Unfocus();return ok;
}
