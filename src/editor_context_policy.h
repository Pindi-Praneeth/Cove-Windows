#pragma once
#include "anim.h"

namespace cove {
enum class FrontContext { Transient, Desktop, App };

// An observed app lives on its foreground monitor, not every monitor with
// a visible background window. Cove's own windows and transient shell
// overlays are not evidence of a context change.
template<class Monitor> struct ForegroundContext {
    Monitor app{};
    void Observe(FrontContext kind, Monitor monitor={}) {
        if(kind==FrontContext::Desktop) app={};
        else if(kind==FrontContext::App) app=monitor;
    }
    bool DesktopOn(Monitor monitor) const { return !app || app!=monitor; }
};

// Single reversible opacity for every editor control, independent of the
// island's geometry and saved profile. Reduced / instant motion snaps.
inline bool StepEditorControls(float& alpha,bool editing,bool instant,float dt) {
    if(instant){alpha=editing?1.f:0.f;return false;}
    return anim::StepOpacity(alpha,editing,dt,5.f);
}
// Retain legibility throughout the short section change: no empty body frame.
// Apply the new content only at the low point, then restore full opacity.
inline bool StepEditorSection(float& alpha,bool pending,bool instant,float dt) {
    constexpr float low=.42f;
    if(instant){alpha=1.f;return pending;}
    const float step=12.f*std::clamp(dt,0.f,.025f);
    alpha=pending?std::max(low,alpha-step):std::min(1.f,alpha+step);
    return pending&&alpha<=low;
}
}
