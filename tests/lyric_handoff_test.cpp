#include "../src/lyric_handoff.h"
#include "../src/island_media_fit.h"
#include "../src/track_title_policy.h"
#include <algorithm>
#include <cassert>
int main(){
    using cove::tracktitle::Display;
    const std::wstring raw=L"MFS Bo instrumental remake | Overwatch 2 soundtrack";
    assert(Display(raw,false)==L"MFS Bo"&&raw==L"MFS Bo instrumental remake | Overwatch 2 soundtrack");
    assert(Display(L"MFS Bo INSTRUMENTAL REMAKE | OVERWATCH 2 SOUNDTRACK")==L"MFS Bo");
    assert(Display(L"Original Song (OFFICIAL MUSIC VIDEO)")==L"Original Song");
    assert(Display(L"Original Song [Lyric Video]")==L"Original Song");
    assert(Display(L"Original Song | Official Audio")==L"Original Song");
    assert(Display(L"Original Song|Official Audio")==L"Original Song");
    assert(Display(L"Original Song — Official Video",true)==L"Original Song");
    assert(Display(L"Actual (Part II) - Something Real (Official Music Video)")==L"Actual (Part II) - Something Real");
    assert(Display(L"Song (Live)",true)==L"Song (Live)");
    assert(Display(L"Song (Remix)",true)==L"Song (Remix)");
    assert(Display(L"The Soundtrack")==L"The Soundtrack");
    assert(Display(L"Learning video editing - Official Video",false)==L"Learning video editing - Official Video");
    assert(Display(L"How to recreate a soundtrack | Overwatch 2 soundtrack",false)==L"How to recreate a soundtrack | Overwatch 2 soundtrack");
    assert(Display(L"Music theory (Lyrics)",false)==L"Music theory (Lyrics)");
    assert(Display(L"(Official Music Video)")==L"(Official Music Video)");
    assert(Display(L"Breaking News | Live")==L"Breaking News | Live");
    assert(Display(L"Genuine instrumental remake",false)==L"Genuine instrumental remake");
    std::wstring longTitle(1100,L'X');auto longRaw=longTitle+L" (Official Music Video)";
    const auto shortTitle=std::wstring(55,L'X')+L"\u2026";
    assert(Display(longRaw)==shortTitle&&Display(longTitle)==shortTitle&&longTitle.size()==1100);
    assert(Display(std::wstring(56,L'X'))==std::wstring(56,L'X'));
    assert(Display(std::wstring(57,L'X'))==shortTitle);
    assert(Display(std::wstring(4100,L'X'))==shortTitle);
    std::wstring surrogate(54,L'X');
    surrogate+=static_cast<wchar_t>(0xd83d);surrogate+=static_cast<wchar_t>(0xde00);surrogate+=L"tail";
    const auto limited=cove::tracktitle::Limit(surrogate);
    assert(limited.size()==57&&limited[54]==static_cast<wchar_t>(0xd83d)&&limited[55]==static_cast<wchar_t>(0xde00)&&limited.back()==L'\u2026');
    assert(cove::islandfit::SongDemand(40,1,false)==68);
    assert(cove::islandfit::SongDemand(300,1,false)==300);
    assert(cove::islandfit::SongDemand(700,1,false)==420);
    assert(cove::islandfit::SongDemand(700,1,true)==700);
    using cove::LyricHandoff;
    LyricHandoff h;
    auto s=h.Step(L"A!",0);assert(s.key==L"A!"&&s.alpha==1);
    s=h.Step(L"B?",.01);assert(s.key==L"A!"&&s.alpha==1&&s.moving);
    s=h.Step(L"B?",.04);assert(s.key==L"A!"&&s.alpha>0&&s.alpha<1);
    float a=s.alpha;
    s=h.Step(L"C.",.05);assert(s.key==L"A!"&&s.alpha<a);
    s=h.Step(L"C.",.09);assert(s.key==L"C."&&s.alpha>0&&s.alpha<1);
    a=s.alpha;s=h.Step(L"D",.091);assert(s.key==L"C."&&s.alpha==a);
    s=h.Step(L"C.",.10);assert(s.key==L"C."&&s.alpha<=1);
    s=h.Step(L"C.",.3);assert(s.key==L"C."&&s.alpha==1&&!s.moving);
    s=h.Step(L"E",.31,true);assert(s.key==L"E"&&s.alpha==1&&!s.moving);
    s=h.Step(L"",.32);assert(s.key.empty()&&s.alpha==0&&!s.moving);
    s=h.Step(L"?",.33);assert(s.key==L"?"&&s.alpha==1);
    h.Reset();s=h.Step(L"Fresh",.34);assert(s.key==L"Fresh"&&s.alpha==1);
    // A delayed frame must present the most recently requested target,
    // never a superseded intermediate line.
    h.Step(L"Never",.35);
    s=h.Step(L"Latest",.7);assert(s.key==L"Latest"&&s.alpha==1);
    // Fractional animated widths used to evict the visualizer even though
    // the cover, title minimum and bars had ample room.
    using namespace cove::islandfit;
    const float thick=44.f,len=610.95f,inner=len-thick,k=thick/34.f;
    const float cover=thick-8.f,bars=21.5f*k,gap=10.f*k,demand=inner;
    const float oldTotal=(cover+demand)+bars+2.f*gap;
    const float oldTitle=demand-(oldTotal-inner);
    const float oldPacked=(cover+oldTitle)+bars+2.f*gap;
    assert(oldPacked>inner&&oldPacked-inner<.01f);
    const double reserved=static_cast<double>(cover)+bars+2.*gap;
    const float fitted=TitleWidth(demand,32.f*k,inner,reserved);
    assert(fitted>=32.f*k&&!Overflows(reserved+fitted,inner));
    assert(reserved+fitted<=inner);
    assert(Overflows(reserved+TitleWidth(demand,32.f*k,70.f,reserved),70.f));
    for(int height=24;height<=60;++height){
        const float th=static_cast<float>(height),scale=std::clamp(th/34.f,.8f,1.35f);
        const float aWidth=th-8.f,bWidth=21.5f*scale,space=10.f*scale;
        const double rest=static_cast<double>(aWidth)+bWidth+2.*space;
        for(int hundredth=60500;hundredth<=61500;++hundredth){
            const float room=static_cast<float>(hundredth)/100.f-th;
            for(float wanted:{580.f,605.f,650.f,740.f,800.f}){
                const float request=std::min(room,wanted),minimum=std::min(request,32.f*scale);
                const float title=TitleWidth(request,minimum,room,rest);
                assert(title>=minimum&&title<=request&&!Overflows(rest+title,room));
                assert(rest+title<=room);
            }
        }
    }
}
