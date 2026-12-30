#include "../src/field_layout_policy.h"
#include "../src/find_edit.h"
#include <cassert>
#include <iostream>
using namespace cove::layout;
static bool inside(Box b,float w,float h){
    return b.x>=0&&b.y>=0&&b.w>0&&b.h>0&&b.x+b.w<=w+.01f&&b.y+b.h<=h+.01f;
}
int main(){
    const auto empty=TextCaret(46,0,0,16);
    assert(empty.bottom-empty.top<=18.4f&&empty.top>=12&&empty.bottom<=34);
    const auto note=TextCaret(34,8,18,12.5f);
    assert(note.bottom-note.top<=14.4f&&note.top>8&&note.bottom<26);
    const auto tight=TextCaret(16,0,16,12.5f);assert(tight.top>=1&&tight.bottom<=15);
    assert(Blink(2,2,500).show&&Blink(2,2,500).nextMs==500);
    assert(!Blink(2.5,2,500).show&&Blink(2.5,2,500).nextMs==500);
    assert(Blink(3,2,500).show);
    assert(Blink(3,2,(std::numeric_limits<unsigned>::max)()).nextMs==0);
    assert(ActionWidth(48,55)>=68);
    assert(ScopeWidth(55,400)==75&&ScopeWidth(150,500)==130&&ScopeWidth(70,48)==48);
    cove::FindEdit edit;std::wstring s=L"test";edit.Clamp(s);edit.blinkAt=2.;
    edit.Set(s,1);assert(edit.blinkAt==-1);edit.blinkAt=3.;
    edit.Insert(s,L"X",100);assert(edit.blinkAt==-1);
    for(float w:{80.f,148.f,216.f,320.f,432.f})for(float h:{48.f,100.f,148.f,216.f,300.f}){
        const auto g=StatusWeather(w,h);
        assert(inside(g.title,w,h)&&inside(g.temperature,w,h)&&inside(g.detail,w,h)&&inside(g.icon,w,h));
        assert(g.title.y+g.title.h<=g.temperature.y);
        assert(g.temperature.x+g.temperature.w<g.icon.x);
        assert(g.icon.y+g.icon.h<=g.detail.y);
        assert(g.tempFont>0&&g.detailFont>0);
    }
    std::cout<<"Font-sized caret, system blink timing, compact control widths and 25 disjoint weather layouts passed\n";
}
