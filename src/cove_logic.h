#pragma once
#include "duration.h"
#include "cove_math.h"
#include <cwctype>
#include <algorithm>
#include <cstdint>

namespace cove {
using Text = std::wstring;
// Completion is transient; a stopped or cancelled timer never pretends to be partly filled.
inline constexpr uint64_t kPinCompletionMs=1200;
constexpr int PinCompletionLevel(uint64_t finished,uint64_t now,bool instant) {
    if(!finished||now<finished||now-finished>=kPinCompletionMs)return 0;
    return instant?8: static_cast<int>((8*(kPinCompletionMs-(now-finished))+kPinCompletionMs-1)/kPinCompletionMs);
}
// Choose a calm break color that remains distinguishable even when the focus
// theme itself is mint. High contrast bypasses custom phase colors.
constexpr uint32_t BreakAccentRgb(uint32_t focus) {
    constexpr uint32_t mint=0x80DDBB, amber=0xF2C66D;
    const int dr=static_cast<int>((focus>>16)&255)-static_cast<int>((mint>>16)&255);
    const int dg=static_cast<int>((focus>>8)&255)-static_cast<int>((mint>>8)&255);
    const int db=static_cast<int>(focus&255)-static_cast<int>(mint&255);
    return dr*dr+dg*dg+db*db<8000 ? amber : mint;
}
// One coordinate contract, for the island, hidden strip and expanded tray.
// Position is normalized 0..1000 across the monitor; the pill's own width
// determines its safe anchor, then larger surfaces clamp independently.
inline float AnchorAlong(float lo, float hi, float len, float position, float margin) {
    const float span = std::max(0.f, hi - lo);
    const float half = std::min(span / 2, std::max(0.f, len / 2 + margin));
    if (half >= span / 2) return lo + span / 2;
    return std::clamp(lo + span * std::clamp(position, 0.f, 1000.f) / 1000, lo + half, hi - half);
}
inline int SurfaceLeft(int lo, int hi, int width, float center) {
    if (width >= hi - lo) return lo + (hi - lo - width) / 2;
    return std::clamp((int)std::lround(center - width / 2.f), lo, hi - width);
}
inline float IslandCenter(int lo, int hi, int widthDip, int position, float dpiScale) {
    return AnchorAlong((float)lo, (float)hi, widthDip * dpiScale, (float)position, 12.f * dpiScale);
}
// The saved anchor is shared by the visible body and its hidden hover strip.
// Along-edge coordinates are x for top, y for either side (work-area bounds).
inline float IslandBodyCenter(float lo,float hi,float savedLen,float actualLen,float position,float margin) {
    const float center=AnchorAlong(lo,hi,savedLen,position,margin);
    const float half=std::min(std::max(0.f,hi-lo)/2,std::max(0.f,actualLen/2+margin));
    return std::clamp(center,lo+half,std::max(lo+half,hi-half));
}
inline int IslandAlongPixels(int lo,int hi,int widthDip,float dpi) {
    const int available=std::max(2,hi-lo-(int)std::ceil(24.f*dpi));
    return std::max(2,std::min((int)std::lround(widthDip*dpi),available));
}
inline int IslandAlongStart(int lo,int hi,int width,int savedWidthDip,int position,float dpi,bool compact) {
    const float center=compact?IslandBodyCenter((float)lo,(float)hi,savedWidthDip*dpi,(float)width,(float)position,12.f*dpi):
        IslandCenter(lo,hi,savedWidthDip,position,dpi);
    return SurfaceLeft(lo,hi,width,center);
}
constexpr bool IslandFloats(bool wasFloating, float depth) {
    // Hysteresis: don't alternate attached/floating on every pointer sample.
    return wasFloating ? depth >= 6.f : depth >= 12.f;
}
// One owner: a pinned/hovered compact island may never coexist with an
// expanded panel, notice, alarm or a still-retracting shell.
constexpr bool CompactVisible(bool pin, bool desktopPin, bool desktop, bool hovered, bool shellBusy) {
    return !shellBusy && ((desktop ? desktopPin : pin) || hovered);
}
// The compact island is a curated clock plus at most two selected items.
// Invalid or old persisted bits cannot create a crowded or duplicate layout.
constexpr int kIslandWidgetDefault = 3; // date + battery
constexpr int kIslandWidgetCount = 8;
constexpr int NormalizeIslandWidgets(int mask) {
    if (mask < 0) return kIslandWidgetDefault;
    int result=0, count=0;
    for(int i=0;i<kIslandWidgetCount && count<2;++i)
        if(mask&(1<<i)){result|=1<<i;++count;}
    return result;
}
constexpr int ToggleIslandWidget(int mask, int index) {
    mask=NormalizeIslandWidgets(mask);
    if(index<0 || index>=kIslandWidgetCount)return mask;
    int bit=1<<index;
    if(mask&bit)return mask&~bit;
    return NormalizeIslandWidgets(mask|bit)==(mask|bit)?mask|bit:mask;
}
inline Text Clean(Text s) {
    auto first = s.find_first_not_of(L" \t");
    if (first == s.npos)
        return {};
    return s.substr(first, s.find_last_not_of(L" \t") - first + 1);
}
inline Text Lower(Text s) {
    for (auto &ch : s)
        ch = (wchar_t)towlower(ch);
    return s;
}
enum class Kind { Unrecognized, Timer, Focus, Volume, Brightness, Task, Note, Value, Invalid };
struct Request {
    Kind kind;
    int value;
    Text text;
};
inline Request Parse(Text input) {
    auto trimmed = Clean(input), q = Lower(trimmed);
    if (q.starts_with(L"calc "))
        q.erase(0, 5);
    if (!q.empty() && (iswdigit(q.front()) || q.front() == L'(' || q.front() == L'-' || q.front() == L'.')) {
        auto value = Expression{}.Compute(q);
        if (value && std::isfinite(*value))
            return {Kind::Value, 0, Result(*value)};
        return {Kind::Invalid, 0, L"Try (12 + 4) * 3 or 10 km to mi"};
    }
    auto at = q.find(L' ');
    if (at == q.npos)
        return {Kind::Unrecognized, 0, {}};
    auto verb = q.substr(0, at), arg = Clean(trimmed.substr(at + 1));
    if (verb == L"timer" || verb == L"focus") {
        int sec = duration::Parse(arg);
        if (!sec || (verb == L"focus" && (sec % 60 || sec > 180 * 60)))
            return {Kind::Invalid, 0, verb == L"timer" ? L"Choose 1 second to 24 hours" : L"Use 1 to 180 whole minutes"};
        return {verb == L"timer" ? Kind::Timer : Kind::Focus, sec,
                verb == L"timer" ? L"Start a timer" : L"Start focus with 5 min breaks"};
    }
    if (verb == L"volume" || verb == L"brightness") {
        if (!arg.empty() && arg.back() == L'%')
            arg.pop_back();
        if (!arg.empty() && arg.size() <= 3 && arg.find_first_not_of(L"0123456789") == arg.npos) {
            int v = std::stoi(arg);
            if (v <= 100)
                return {verb == L"volume" ? Kind::Volume : Kind::Brightness, v, L"Set " + verb + L" to " + std::to_wstring(v) + L"%"};
        }
        return {Kind::Invalid, 0, L"Choose a percentage from 0 to 100"};
    }
    if (verb == L"note") return {Kind::Note, 0, arg};
    if (verb == L"task")
        return {Kind::Task, 0, arg};
    return {Kind::Unrecognized, 0, {}};
}
// An automatic rule fires once on entry. Manually stopping it suppresses the rest of that event.
// Preset nudges are independent from typed minutes. Reject invalid input instead of rounding it.
inline int ExactMinutes(const std::wstring& text, int limit) {
    int sec = duration::Parse(text);
    return sec > 0 && sec % 60 == 0 && sec / 60 <= limit ? sec / 60 : 0;
}
inline float DrawerSpan(float pill, float full, float depth, float height, float initial) {
    if (depth <= initial) return full;
    float t = std::clamp((height - initial) / ((depth - initial) * .74f), 0.f, 1.f);
    return pill + (full - pill) * t * t * (3.f - 2.f * t);
}
struct Trigger {
    bool previous = false;
    bool Edge(bool now) {
        bool start = now && !previous;
        previous = now;
        return start;
    }
};
struct Change {
    bool applied = false;
    bool before = false;
    bool Set(bool enable, bool old) {
        before = old;
        applied = enable && !old;
        return applied;
    }
    bool Restore(bool current) const { return applied && current && !before; }
};
} // namespace cove
