#pragma once
#include <string_view>
namespace cove::trends {
enum Metric { Cpu, Ram, Gpu, Disk, Network, Count };
constexpr int Default = Cpu | (Ram<<3) | (Gpu<<6) | (Network<<9);
constexpr int Slot(int packed,int slot) { return slot>=0&&slot<4 ? (packed>>(3*slot))&7 : Cpu; }
constexpr bool Has(int packed,int metric) { for(int i=0;i<4;++i) if(Slot(packed,i)==metric)return true; return false; }
constexpr int Normalize(int packed) { if(packed<0||packed>4095)return Default;int seen=0;for(int i=0;i<4;++i){int m=Slot(packed,i);if(m>=Count||(seen&(1<<m)))return Default;seen|=1<<m;}return packed; }
constexpr int Next(int packed,int slot) { packed=Normalize(packed); if(slot<0||slot>=4)return packed;const int old=Slot(packed,slot);for(int i=1;i<Count;++i){int m=(old+i)%Count;if(!Has(packed,m))return (packed&~(7<<(3*slot)))|(m<<(3*slot));}return packed; }
constexpr int ThreeCharts=128; // separate from the legacy detail flags
constexpr int VisibleCount(int details){return (details&ThreeCharts)?3:4;}
constexpr bool HasVisible(int packed,int metric,int details){for(int i=0;i<VisibleCount(details);++i)if(Slot(packed,i)==metric)return true;return false;}
constexpr int NextVisible(int packed,int slot,int details){
    packed=Normalize(packed);if(slot<0||slot>=VisibleCount(details))return packed;
    const int old=Slot(packed,slot);
    for(int i=1;i<Count;++i){
        const int candidate=(old+i)%Count;
        if(HasVisible(packed,candidate,details))continue;
        int updated=(packed&~(7<<(3*slot)))|(candidate<<(3*slot));
        if(VisibleCount(details)==3&&candidate==Slot(packed,3))updated=(updated&~(7<<9))|(old<<9);
        return updated;
    }
    return packed;
}
constexpr int Third(int m) { return m>=Gpu&&m<Count?m:Gpu; }
constexpr bool ValidExe(std::wstring_view s) {
 if(s.size()<8||s.size()>=260||!((s[0]>=L'A'&&s[0]<=L'Z')||(s[0]>=L'a'&&s[0]<=L'z'))||s[1]!=L':'||s[2]!=L'\\')return false;
 auto end=s.substr(s.size()-4);if(end[0]!=L'.'||(end[1]!=L'e'&&end[1]!=L'E')||(end[2]!=L'x'&&end[2]!=L'X')||(end[3]!=L'e'&&end[3]!=L'E'))return false;
 for(std::size_t i=3;i<s.size();++i)if(s[i]<32||std::wstring_view(L"\"<>|:*?/").find(s[i])!=std::wstring_view::npos)return false;
 for(std::size_t at=3;at<s.size();){auto next=s.find(L'\\',at);auto part=s.substr(at,next==std::wstring_view::npos?s.size()-at:next-at);if(part.empty()||part==L"."||part==L".."||part.back()==L'.'||part.back()==L' ')return false;if(next==std::wstring_view::npos)break;at=next+1;}return true;
}
}
