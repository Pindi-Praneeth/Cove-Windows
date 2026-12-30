#include "../src/notice_policy.h"
#include <cassert>
#include <iostream>

using namespace sys::notice;

int main() {
    // Simulated timing: writes every 20ms could indefinitely defer the old
    // trailing 150ms deadline. The first deadline is fixed at 70ms.
    Gate gate;
    assert(gate.Changed()==Arm::Settle);
    const auto firstDue=Delay(Arm::Settle);
    for(unsigned t=20;t<firstDue;t+=20)assert(gate.Changed()==Arm::None);
    assert(firstDue==70 && kPollMs==3000);
    assert(!gate.Begin(false)); // fallback poll never races the pending read
    assert(gate.Begin(true));
    assert(!gate.Begin(false)); // one in-flight reader
    // A burst arrives while the query holds the old file stamp.
    assert(gate.Changed()==Arm::None);
    assert(gate.Changed()==Arm::None);
    assert(gate.Finished(true,true)==Arm::Settle);
    assert(gate.Begin(true));
    assert(gate.Finished(true,true)==Arm::None);
    assert(!gate.Begin(true)); // stray callback
    // A lock failure on a real change retries once and then leaves the
    // unchanged three-second fallback. A periodic read alone never retries.
    assert(gate.Changed()==Arm::Settle && gate.Begin(true));
    assert(gate.Finished(false,true)==Arm::Retry && Delay(Arm::Retry)==60);
    assert(gate.Changed()==Arm::None&&gate.retried); // a coalesced event must not cancel the pending retry
    assert(gate.Begin(true));
    assert(gate.Finished(false,true)==Arm::None);
    assert(gate.Begin(false));
    assert(gate.Finished(false,false)==Arm::None);
    assert(gate.Changed()==Arm::Settle && gate.Begin(true));
    assert(gate.Finished(false,true)==Arm::Retry);
    assert(gate.Begin(true));
    assert(gate.Finished(true,true)==Arm::None);

    // The one follow-up to an empty event may be needed if SQLite commits
    // just after the first query. It cannot turn into an idle polling loop.
    assert(gate.Changed()==Arm::Settle&&gate.Begin(true));
    assert(gate.Finished(true,true,true)==Arm::Confirm && Delay(Arm::Confirm)==110);
    assert(gate.Begin(true));
    assert(gate.Finished(true,true,true)==Arm::None);
    assert(gate.Begin(false));
    assert(gate.Finished(true,false,true)==Arm::None);
    assert(!gate.Begin(true));

    StampGate stamps;
    assert(stamps.Needs(123,false));
    stamps.Success(123);
    assert(!stamps.Needs(123,false)); // unchanged safety poll is still stat-only
    assert(stamps.Needs(123,true)); // exact DB/WAL event can precede file stamp
    stamps.Success(123);
    assert(stamps.Needs(123,true)); // a second relevant event with unchanged stamp still reads
    assert(!stamps.Needs(123,false));
    assert(stamps.Needs(124,false));
    assert(RelevantFile(L"wpndatabase.db")&&RelevantFile(L"WpnDatabase.DB-WAL"));
    assert(RelevantFile(L"wpndatabase.db-journal"));
    assert(!RelevantFile(L"wpndatabase.db-shm")&&!RelevantFile(L"wpndatabase.db.bak"));
    assert(!RelevantFile(L"folder\\wpndatabase.db")&&!RelevantFile(L"unrelated.tmp"));

    ToastDwell dwell;
    assert(!dwell.Active()&&dwell.Expedite(1)==0);
    assert(dwell.Begin(1000,false)==6000&&dwell.Remaining(1000)==6000);
    assert(dwell.Expedite(1400)==2300); // preserve 2.7s reading time from start
    assert(dwell.Remaining(1800)==1900&&dwell.Expedite(1800)==0); // don't reset the shorter timer
    assert(dwell.Remaining(3700)==0);
    assert(dwell.Begin(8000,false)==6000);
    assert(dwell.Expedite(12000)==1&&dwell.Remaining(12000)==0); // already read, let next show now
    assert(dwell.Begin(20000,true)==2700&&dwell.Expedite(20200)==0);
    dwell.Clear();
    assert(!dwell.Active()&&dwell.Expedite(25000)==0);

    auto text=Format(L"Mail",L" New subject ",L"Line one\r\nLine two");
    assert(text.heading==L"Mail  \u00B7  New subject" && text.detail==L"Line one Line two");
    text=Format(L"Mail",L"Subject",L"");
    assert(text.heading==L"Mail" && text.detail==L"Subject");
    text=Format(L"Mail",L"Mail",L"Mail");
    assert(text.heading==L"Mail" && text.detail.empty());
    text=Format(L"",L"",L"message");
    assert(text.heading==L"message" && text.detail.empty());

    // Model relative bounds through attached, floating and side reveal
    // sizes, with actions, one/two text rows and optional artwork.
    int layouts=0, visible=0;
    for(bool side:{false,true})for(bool heading:{false,true})for(bool detail:{false,true})
        for(bool action:{false,true})for(bool art:{false,true})
        for(float w:{40.f,96.f,100.f,130.f,184.f,240.f,300.f,450.f,760.f,1080.f})
            for(float h:{22.f,38.f,40.f,56.f,85.f,120.f,300.f,520.f}) {
                ++layouts;
                auto l=Fit(w,h,side,heading,detail,action,art);
                if(!l.show)continue;
                ++visible;
                const auto bounds=[&](Box r){return r.x>=0&&r.y>=0&&r.w>0&&r.h>0&&r.x+r.w<=w&&r.y+r.h<=h;};
                assert(bounds({l.iconX-l.iconD/2.f,l.iconY-l.iconD/2.f,l.iconD,l.iconD}));
                if(heading){assert(bounds(l.heading)); assert(l.iconX+l.iconD/2.f+8.f<=l.heading.x);}
                if(detail){assert(bounds(l.detail)); assert(l.iconX+l.iconD/2.f+8.f<=l.detail.x);}
                if(heading&&detail)assert(l.heading.y+l.heading.h<=l.detail.y);
                if(action){
                    assert(bounds(l.chip));
                    const auto separate=[&](Box r){return side?r.y+r.h<=l.chip.y:r.x+r.w<=l.chip.x;};
                    if(heading)assert(separate(l.heading));
                    if(detail)assert(separate(l.detail));
                }
            }
    auto wide=Fit(800,56,false,true,true,false,false);
    auto compact=Fit(300,56,false,true,true,false,false);
    auto sidebar=Fit(300,300,true,true,true,true,true);
    assert(wide.show&&wide.iconX<30.f&&wide.heading.w>730.f);
    assert(compact.show&&compact.heading.w>230.f&&sidebar.show);
    assert(Opacity(800,40,false,false,false)==0.f&&Opacity(800,48,false,false,false)==.5f&&Opacity(800,56,false,false,false)==1.f);
    const float minSide=MinWidth(true,true,true);
    assert(Opacity(minSide,300,true,true,true)==0.f&&Opacity(minSide+20.f,300,true,true,true)==.5f);
    assert(Opacity(300,300,true,true,true)==1.f);

    struct Rgb { float r,g,b,a; };
    const Rgb white{1,1,1,1},black{0,0,0,1};
    const auto glass=CueSurface(Rgb{.05f,.05f,.06f,1},Rgb{.92f,.92f,.95f,.17f},Rgb{1,1,1,.20f});
    assert(glass.a==1.f&&Luma(glass)<.1f&&Contrast(glass,LegibleInk(glass,white))>=4.5f);
    const auto pale=CueSurface(Rgb{.94f,.94f,.96f,1},Rgb{.98f,.98f,.98f,.36f},Rgb{0,0,0,.16f});
    assert(pale.a==1.f&&Contrast(pale,LegibleInk(pale,black))>=4.5f);
    const Rgb grey{.5f,.5f,.5f,1};
    assert(Contrast(grey,LegibleInk(grey,grey))>=4.5f);
    for(float base:{0.f,.18f,.45f,.65f,1.f})for(float shade:{0.f,.4f,.9f,1.f})
        for(float alpha:{.06f,.17f,.36f,1.f}) {
            auto r=CueSurface(Rgb{base,base,base,1},Rgb{shade,shade,shade,alpha},grey);
            assert(Contrast(r,LegibleInk(r,grey))>=4.5f);
        }
    std::cout<<"Notification scheduling: 70ms fixed window (old 150ms trailing), 60ms bounded event retry, 110ms empty-event confirmation; exact DB/WAL names and queued-toast dwell; "
             <<visible<<"/"<<layouts<<" visible layouts in bounds; glass/contrast cases PASS\n";
}