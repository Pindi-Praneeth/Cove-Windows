#pragma once
#include <algorithm>
#include <cmath>
namespace cove {
struct FindLandingLayout{
    static constexpr int shortcuts=5;
    static constexpr float quickH=49.f,headerH=25.f,recentH=32.f,gap=6.f;
    int cols,recent;float height;
    static int Columns(float width){return std::clamp(static_cast<int>(width/64.f),1,shortcuts);}
    int QuickRows()const{return (shortcuts+cols-1)/cols;}
    float HeaderTop()const{return QuickRows()*quickH+gap;}
    float RecentTop()const{return HeaderTop()+headerH;}
    int BrowseIndex()const{return shortcuts+recent;}
    int ThemesIndex()const{return BrowseIndex()+1;}
    int ClearIndex()const{return ThemesIndex()+1;}
    int Count()const{return ThemesIndex()+1+(recent?1:0);}
    float Content()const{return recent?RecentTop()+recent*recentH:QuickRows()*quickH;}
    float MaxScroll()const{return (std::max)(0.f,Content()-height);}
    float Clamp(float off)const{return std::clamp(off,0.f,MaxScroll());}
    bool Scrolls(int i)const{return i<BrowseIndex()||(recent&&i==ClearIndex());}
    float Top(int i)const{
        return i<shortcuts?(i/cols)*quickH:i<BrowseIndex()?RecentTop()+(i-shortcuts)*recentH:HeaderTop();
    }
    float HeightOf(int i)const{return i<shortcuts?quickH:i<BrowseIndex()?recentH:headerH;}
    float Reveal(float off,int i)const{
        if(!Scrolls(i))return Clamp(off);
        const float top=Top(i),bottom=top+HeightOf(i);
        if(top<off)off=top;else if(bottom>off+height)off=bottom-height;
        return Clamp(off);
    }
    int InView(int i,float off)const{
        if(!Scrolls(i)||(Top(i)>=off&&Top(i)+HeightOf(i)<=off+height))return i;
        for(int j=0;j<BrowseIndex();++j)if(Top(j)+HeightOf(j)>off&&Top(j)<off+height)return j;
        return 0;
    }
    int Move(int i,int delta,bool vertical)const{
        i=std::clamp(i,0,Count()-1);
        if(!vertical)return std::clamp(i+delta,0,Count()-1);
        if(delta>0){
            if(i<shortcuts)return i+cols<shortcuts?i+cols:shortcuts;
            return std::clamp(i+1,0,Count()-1);
        }
        if(i>=shortcuts)return i==shortcuts?((shortcuts-1)/cols)*cols:i-1;
        return (std::max)(0,i-cols);
    }
};
}
