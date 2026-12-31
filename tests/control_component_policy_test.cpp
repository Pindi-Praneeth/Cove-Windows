#include "control_component_policy.h"
#include <cassert>
int main(){
    using namespace cove::control_component;
    static_assert(kRadius==8.f);
    static_assert(kHoverEase==16.f && kPressEase==26.f && kCardHoverEase==14.f);
    static_assert(Radius(0)==0 && Radius(4)==2 && Radius(16)==8);
    static_assert(Radius(22)==8 && Radius(27)==8 && Radius(39)==8);
    // Fractional DPI/scaling and very small bounds preserve the old radius cap.
    for(int h=0;h<=320;++h){
        const float height=h*.25f;
        const float expected=height*.5f<8.f?height*.5f:8.f;
        assert(Radius(height)==expected);
        assert(Radius(height)<=height*.5f && Radius(height)<=kRadius);
    }
}