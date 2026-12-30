#pragma once

#include <algorithm>
#include <cmath>
#include <cwctype>
#include <cstdint>
#include <string>
#include <string_view>

namespace sys::notice {

inline constexpr unsigned kSettleMs = 70; // first write arms; following writes do not postpone it
inline constexpr unsigned kRetryMs = 60; // a single fast retry of an event-driven failed read
inline constexpr unsigned kConfirmMs = 110; // one post-empty event confirmation if the first read preceded COMMIT
inline constexpr unsigned kPollMs = 3000; // unchanged missed-event fallback

enum class Arm { None, Settle, Retry, Confirm };
inline unsigned Delay(Arm a) { return a == Arm::Retry ? kRetryMs : a == Arm::Confirm ? kConfirmMs : kSettleMs; }

// Call under the owner's scheduler mutex. One single-flight reader, one
// outstanding one-shot timer. Events during a read leave a dirty edge even
// if the previous read observed the old database stamp.
struct Gate {
    bool armed = false, busy = false, dirty = false, retried = false;

    Arm Changed() {
        dirty = true;
        if (busy) { retried = false; return Arm::None; }
        if (armed) return Arm::None; // retry already due: don't silently turn it into a stamp-skip
        retried = false;
        armed = true;
        return Arm::Settle;
    }

    bool Begin(bool fromSettle) {
        if (fromSettle) {
            if (!armed) return false; // stale callback
            armed = false;
        } else if (armed) {
            return false; // a change read is already due
        }
        if (busy) return false;
        busy = true;
        dirty = false;
        return true;
    }

    Arm Finished(bool ok, bool fromSettle, bool empty=false) {
        busy = false;
        if (ok && !empty) retried = false;
        if (dirty) { // work that arrived while this read was in flight
            armed = true;
            return Arm::Settle;
        }
        if ((!ok||empty) && fromSettle && !retried) {
            retried = true;
            armed = true;
            return ok?Arm::Confirm:Arm::Retry;
        }
        return Arm::None;
    }
};

// A specific DB/WAL change is evidence even if cached file size/time has
// not advanced yet. Only the existing missed-event poll is stamp-gated.
struct StampGate {
    int64_t good=0;
    bool known=false;
    bool Needs(int64_t stamp,bool event) const { return event||!known||stamp!=good; }
    void Success(int64_t stamp) { known=true;good=stamp; }
};

inline bool ExactFile(std::wstring_view name,std::wstring_view target) {
    if(name.size()!=target.size())return false;
    for(size_t i=0;i<name.size();++i){
        wchar_t ch=name[i];
        if(ch>=L'A'&&ch<=L'Z')ch=static_cast<wchar_t>(ch-L'A'+L'a');
        if(ch!=target[i])return false;
    }
    return true;
}
inline bool RelevantFile(std::wstring_view name) {
    return ExactFile(name,L"wpndatabase.db")||ExactFile(name,L"wpndatabase.db-wal")
        ||ExactFile(name,L"wpndatabase.db-journal");
}

// A lone toast retains its full reading time. If another arrives, only
// an active Windows-toast pill may shorten its own dwell, never alarms,
// timer-completion notices, download progress or recording actions.
inline constexpr unsigned kToastFullMs=6000,kToastQueuedMs=2700;
struct ToastDwell {
    uint64_t start=0,deadline=0;
    bool Active() const {return deadline!=0;}
    void Clear(){start=deadline=0;}
    unsigned Begin(uint64_t now,bool waiting){
        start=now;
        const unsigned delay=waiting?kToastQueuedMs:kToastFullMs;
        deadline=now+delay;
        return delay;
    }
    unsigned Remaining(uint64_t now) const {
        return deadline>now?static_cast<unsigned>(deadline-now):0;
    }
    unsigned Expedite(uint64_t now){
        if(!Active()||deadline<=start+kToastQueuedMs)return 0;
        deadline=start+kToastQueuedMs;
        return (std::max)(1u,Remaining(now));
    }
};

// Don't waste the second line by repeating the app when a toast has
// title and body; keep the sender and title on the first line together.
struct Words { std::wstring heading, detail; };
inline std::wstring OneLine(const std::wstring& text) {
    std::wstring out;
    out.reserve(text.size());
    bool gap = false;
    for (wchar_t ch : text) {
        if (std::iswspace(ch)) { gap = !out.empty(); continue; }
        if (gap) out += L' ';
        gap = false;
        out += ch;
    }
    return out;
}
inline Words Format(const std::wstring& app, const std::wstring& title, const std::wstring& body) {
    auto a = OneLine(app), t = OneLine(title), b = OneLine(body);
    if (t == a) t.clear();
    if (b == t || b == a) b.clear();
    if (a.empty()) return {t.empty() ? b : t, t.empty() ? std::wstring{} : b};
    if (t.empty()) return {a, b};
    if (b.empty()) return {a, t}; // a title-only toast still gets two clean lines
    return {a + L"  \u00B7  " + t, b};
}

struct Box { float x=0, y=0, w=0, h=0; };
struct Layout {
    bool show=false;
    float iconX=0, iconY=0, iconD=0;
    Box heading, detail, chip;
};

inline float MinWidth(bool side,bool action,bool art) {
    const float pad=side?14.f:4.f, iconD=art?32.f:28.f;
    return (std::max)(100.f,pad*2.f+iconD+10.f+(action?(side?104.f:160.f):48.f));
}
inline float Opacity(float w,float h,bool side,bool action,bool art) {
    // In an attached/floating top banner the depth grows; on the side
    // the width grows instead. Fade in from the point the content fits.
    const float v=side?(w-MinWidth(side,action,art))/40.f:(h-40.f)/16.f;
    return std::clamp(v,0.f,1.f);
}

// Relative to the existing visible body. Never alter the outer shape or
// reveal timing; small intermediate frames simply wait until content fits.
inline Layout Fit(float w, float h, bool side, bool heading, bool detail, bool action, bool art) {
    Layout l;
    if (w < MinWidth(side,action,art) || h < 40 || (!heading && !detail) || (side && action && h < 85)) return l;
    const float pad = side ? 14.f : 4.f;
    const float iconD = art ? 32.f : 28.f;
    float cy = side ? (std::min)(70.f, h/2.f) : h/2.f;
    constexpr float chipW=104.f, chipH=26.f, gap=8.f;
    // Side actions sit below the text. Reserve actual room, even on a short sidebar.
    if (side && action) cy = (std::min)(cy, h - 20.f - gap - chipH - 4.f);
    const float left = pad + iconD + 10.f, right = w - pad;
    float textW = right - left;
    if (action && !side) {
        textW -= chipW + gap;
        l.chip = {right-chipW, cy-chipH/2.f, chipW, chipH};
    } else if (action) {
        if (textW < chipW) return {};
        l.chip = {left, cy+20.f+gap, chipW, chipH};
    }
    if (textW < 48.f || cy < 19.f || cy > h-20.f) return {};
    l.show = true;
    l.iconX = pad+iconD/2.f; l.iconY = cy; l.iconD = iconD;
    if (heading && detail) {
        l.heading = {left, cy-19.f, textW, 20.f};
        l.detail = {left, cy+2.f, textW, 18.f};
    } else if (heading) {
        l.heading = {left, cy-11.f, textW, 22.f};
    } else {
        l.detail = {left, cy-9.f, textW, 18.f};
    }
    return l;
}

// Pure sRGB contrast evaluation. Surface compositing uses the original
// translucent card's alpha, rather than turning a white glass tint opaque.
template<class C> float Luma(const C& c) {
    auto linear=[](float v){return v<=.04045f?v/12.92f:std::pow((v+.055f)/1.055f,2.4f);};
    return .2126f*linear(c.r)+.7152f*linear(c.g)+.0722f*linear(c.b);
}
template<class C> float Contrast(const C& a,const C& b) {
    const auto x=Luma(a),y=Luma(b);
    return ((std::max)(x,y)+.05f)/((std::min)(x,y)+.05f);
}
template<class C> C Composite(C base,C top,float amount=1.f) {
    const float a=std::clamp(top.a*amount,0.f,1.f);
    return {base.r+(top.r-base.r)*a,base.g+(top.g-base.g)*a,base.b+(top.b-base.b)*a,1.f};
}
template<class C> C CueSurface(C veil,C card,C track) {
    return Composite(Composite(veil,card),track,.22f);
}
template<class C> C LegibleInk(C bg,C ink) {
    ink.a=1.f;
    if (Contrast(bg,ink)>=4.5f) return ink;
    const C dark{0,0,0,1}, light{1,1,1,1};
    return Contrast(bg,dark)>=Contrast(bg,light)?dark:light;
}

} // namespace sys::notice