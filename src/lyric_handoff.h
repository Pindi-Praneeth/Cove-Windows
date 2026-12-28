#pragma once
#include <algorithm>
#include <string>

namespace cove {
// One presented key, one pending target. A replacement is never drawn while
// the old key still has opacity. Retargeting an unfinished fade uses the
// *last rendered* state, not a line that was only requested.
class LyricHandoff {
public:
    struct Sample { std::wstring key; float alpha=0; bool moving=false; };
    Sample Step(const std::wstring& next,double now,bool immediate=false) {
        if (immediate || next.empty() || shown.empty()) {
            shown=next;target=next;alpha=next.empty()?0.f:1.f;phase=Phase::Still;
            return Read();
        }
        if(next!=target) {
            target=next;
            if(phase!=Phase::Out||target==shown) {
                phase=target==shown?Phase::In:Phase::Out;
                began=now;from=alpha;
            }
        }
        if(phase==Phase::Still && target!=shown) {
            phase=Phase::Out;began=now;from=alpha;
        }
        if(phase==Phase::Out) {
            const double elapsed=(std::max)(0.,now-began);
            if(elapsed>=kOut || from<=0.f) {
                const bool alreadyClear=from<=0.f;
                shown=target;phase=Phase::In;from=0;
                began=alreadyClear?now:began+kOut;
                // If the old sample was already transparent there is no
                // reason to wait out an additional old-line phase.
                if(began>now)began=now;
                alpha=0;
            } else alpha=from*(1.f-Ease(elapsed/kOut));
        }
        if(phase==Phase::In) {
            const double elapsed=(std::max)(0.,now-began);
            alpha=from+(1.f-from)*Ease(elapsed/kIn);
            if(elapsed>=kIn){alpha=1;phase=Phase::Still;}
        }
        return Read();
    }
    void Reset(){*this=LyricHandoff{};}
private:
    enum class Phase { Still, Out, In };
    static constexpr double kOut=.075,kIn=.115;
    static float Ease(double t) {
        const float u=(float)(std::clamp)(t,0.,1.);
        return u*u*(3.f-2.f*u);
    }
    Sample Read()const{return{shown,alpha,phase!=Phase::Still};}
    std::wstring shown,target;
    float alpha=0,from=0;
    double began=0;
    Phase phase=Phase::Still;
};
}
