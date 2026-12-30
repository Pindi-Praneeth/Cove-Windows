#pragma once
// Attribution is local and inert until the user deliberately activates the link.
#include <string_view>
#include "ui.h"
#include "sys.h"
namespace weather_credit {
inline constexpr wchar_t kLabel[] = L"Open-Meteo";
inline constexpr wchar_t kName[] = L"Weather data by Open-Meteo (licence)";
inline constexpr wchar_t kUrl[] = L"https://open-meteo.com/en/license";
inline void Open() { sys::OpenUri(kUrl); }
inline bool Face(const char* key) {
    const std::string_view name(key);
    return name.starts_with("wx.") || name == "clock.wx" || name == "clock.today";
}
inline void Link(Ui& ui, uint32_t id, D2D1_RECT_F r, Color ink,
                 bool live = true, float size = 10.5f, Align align = Align::Left,
                 const wchar_t* label = kLabel) {
    if (Width(r) <= 0 || Height(r) <= 0) return;
    Canvas& c = ui.C();
    const float wanted = c.Measure(label, Weight::Medium, size);
    if(wanted>Width(r)&&label!=kLabel)label=kLabel;
    if(c.Measure(label,Weight::Medium,size)>Width(r))size=(std::max)(9.5f,size*Width(r)/c.Measure(label,Weight::Medium,size));
    const float textW = (std::min)(Width(r), c.Measure(label, Weight::Medium, size));
    const float x = align == Align::Center ? (r.left+r.right-textW)/2.f : align == Align::Right ? r.right-textW : r.left;
    D2D1_RECT_F hit{(std::max)(r.left,x-5),r.top,(std::min)(r.right,x+textW+5),r.bottom};
    Ui::Hit h = live ? ui.Button(id, hit) : Ui::Hit{};
    if (live) ui.Name(kName);
    c.Text(label, r, Weight::Medium, size, ink, align);
    const float y = (std::min)(r.bottom-1.f,(r.top+r.bottom+size)/2.f);
    // A quiet source label stays visible; emphasize the link when interacting.
    if (h.hover || ui.Focused() == id) c.Line({x,y}, {x+textW,y}, ink, .8f, false);
    if (h.clicked) Open();
}
}
