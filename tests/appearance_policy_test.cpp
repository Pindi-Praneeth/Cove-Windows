#include "appearance_policy.h"
#include "app_icon_policy.h"
#include <cassert>
#include <limits>
int main() {
    // App choice is independent of Windows taskbar light/dark preference.
    static_assert(app_icon::Choice(0)==app_icon::kBlack&&app_icon::Choice(1)==app_icon::kWhite);
    static_assert(app_icon::Choice(-1)==app_icon::kBlack&&app_icon::Choice(2)==app_icon::kBlack);
    static_assert(app_icon::AppResource(0)==101&&app_icon::AppResource(1)==102);
    static_assert(app_icon::TrayResource(false)==103&&app_icon::TrayResource(true)==104);
    static_assert(app_icon::ShortcutIndex(0)==-101&&app_icon::ShortcutIndex(1)==-102);
    using namespace appearance_policy;
    assert(Material(2,true,1,false)==1 && Material(2,true,0,false)==0);
    assert(Material(2,true,-1,false)==2 && Material(2,false,1,false)==2);
    assert(Material(2,true,1,true)==0);
    assert(PaletteQuery(L"themes") && PaletteQuery(L" THEME ") && !PaletteQuery(L"themes x"));
    for(int i=0;i<8;++i) {
        assert(Frosted(i)==(i==2||i==6));
        for(int j=0;j<8;++j) {
            // Both directions and interrupted transition: never remove blur
            // while rendering from glass unless high contrast requires it.
            assert(Backdrop(Frosted(j),Frosted(i),Frosted(i),true,false)==(Frosted(j)||Frosted(i)));
            assert(Backdrop(Frosted(j),Frosted(i),Frosted(j),false,false)==Frosted(j));
            assert(!Backdrop(Frosted(j),Frosted(i),Frosted(i),true,true));
        }
    }
    auto album=[](bool enabled=true,bool preview=false,bool contrast=false,bool present=true,bool playing=true,
                  bool art=true,uint64_t id=88,float h=45.f,float c=.5f) {
        return AdaptiveCover(enabled,preview,contrast,present,playing,art,id,h,c);
    };
    assert(album()==88);
    assert(album(false)==0 && album(true,true)==0 && album(true,false,true)==0);
    assert(album(true,false,false,false)==0 && album(true,false,false,true,false)==0);
    assert(album(true,false,false,true,true,false)==0);
    assert(album(true,false,false,true,true,true,0)==0);
    assert(album(true,false,false,true,true,true,88,45.f,.01f)==0);
    assert(album(true,false,false,true,true,true,88,std::numeric_limits<float>::quiet_NaN(),.5f)==0);
    assert(album(true,false,false,true,true,true,88,45.f,1.1f)==0);
}
