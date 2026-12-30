#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace cove {
inline constexpr uint64_t kFindInteractionGraceMs=750;
// A captured scrollbar may leave the live region. A short internal wheel or
// press also protects against an activation message while the pointer is still
// inside Cove. Outside activation without capture remains intentional.
inline bool FindInteractionProtected(bool launching,bool captured,bool inside,uint64_t now,uint64_t until){
    return launching||captured||(inside&&now<until);
}
enum class FindWheelRoute { Ordinary, Scroll, Ignore };
inline FindWheelRoute RouteFindWheel(bool find,bool horizontal,bool inside){
    if(!find)return FindWheelRoute::Ordinary;
    return horizontal||!inside?FindWheelRoute::Ignore:FindWheelRoute::Scroll;
}
// Remap the selected row in the last rendered list to the current command ID.
// A missing ID is NOT an invitation to run the command which slid into that row.
inline int ResolveFindCommand(const std::vector<int>& shown,const std::vector<int>& current,int index,bool unavailable=false){
    if(unavailable||current.empty())return -1;
    if(shown.empty())return std::clamp(index,0,static_cast<int>(current.size())-1);
    const int id=shown[static_cast<std::size_t>(std::clamp(index,0,static_cast<int>(shown.size())-1))];
    const auto it=std::find(current.begin(),current.end(),id);
    return it==current.end()?-1:static_cast<int>(it-current.begin());
}

struct FindResultsLayout {
    static constexpr float rowH=49.f;
    int count,cols;
    float height;
    struct Range {int first,end;};
    int Rows() const {return (count+cols-1)/cols;}
    float Content() const {return static_cast<float>(Rows())*rowH;}
    float MaxScroll() const {return (std::max)(0.f,Content()-height);}
    float ClampScroll(float v) const {return std::clamp(v,0.f,MaxScroll());}
    int ClampIndex(int i) const {return std::clamp(i,0,(std::max)(0,count-1));}
    float Reveal(float offset,int index) const {
        float top=static_cast<float>(ClampIndex(index)/cols)*rowH;
        if(top<offset)offset=top;
        else if(top+rowH>offset+height)offset=top+rowH-height;
        return ClampScroll(offset);
    }
    Range Visible(float offset) const {
        offset=ClampScroll(offset);
        const int first=(std::min)(count,static_cast<int>(std::floor(offset/rowH))*cols);
        const int end=(std::min)(count,static_cast<int>(std::ceil((offset+height)/rowH))*cols);
        return {first,(std::max)(first,end)};
    }
    int SelectionInView(int selected,float offset) const {
        if(count<=0)return 0;
        offset=ClampScroll(offset);
        int first=static_cast<int>(std::ceil(offset/rowH-.0001f))*cols;
        int last=static_cast<int>(std::floor((offset+height)/rowH+.0001f))*cols-1;
        last=(std::min)(last,count-1);
        if(first>last){const auto v=Visible(offset);first=v.first;last=(std::max)(first,v.end-1);}
        return std::clamp(ClampIndex(selected),ClampIndex(first),ClampIndex(last));
    }
};
}
