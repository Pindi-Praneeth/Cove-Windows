#pragma once
namespace cove {
struct Palette {
    const wchar_t *name, *detail;
    int look, background, accent;
};
inline constexpr int FirstPalette = 200;
inline constexpr Palette palettes[] = {
    {L"Cove", L"Blue on ink", 3, 0x0B0B0D, 0x5B8CFF},  {L"Fjord", L"Cool blue", 3, 0x142130, 0x83CFFF},
    {L"Grove", L"Forest green", 3, 0x14261F, 0x8DD8B7},        {L"Bloom", L"Rose on plum", 3, 0x2A1D2B, 0xFF9DAD},
    {L"Mist", L"Frosted glass", 2, 0x344859, 0xA4D8F8},        {L"Paper", L"Blue on light", 1, 0xF7F7F9, 0x2F63E0},
    {L"Starfall", L"Night sky", 5, 0x1C1531, 0xC9A4FF},        {L"Mercury", L"Polished metal", 7, 0x343435, 0xD3DAE5},
    {L"Cocoa", L"Toffee on espresso", 3, 0x291E1C, 0xF3CFAF},  {L"Poppy", L"Vermilion on charcoal", 3, 0x201C1D, 0xFF8167},
    {L"Orchid", L"Lilac on aubergine", 3, 0x311F3A, 0xE1B4F7}, {L"Sunrise", L"Gold on indigo", 3, 0x24243B, 0xFFD180},
    {L"Glacier", L"Teal on light", 1, 0xF2F6F7, 0x00716E},     {L"Sakura", L"Rose on light", 1, 0xF8F4F5, 0xAA3655},
    {L"Canopy", L"Lime on moss", 3, 0x19251A, 0xC0E778},       {L"Lagoon", L"Azure on deep teal", 3, 0x0C2630, 0x66E2F3},
    {L"Onyx", L"Monochrome", 3, 0x101010, 0xE5E5E5},           {L"Midnight", L"Cobalt on ink", 3, 0x0C1223, 0x90A8FF},
    {L"Ember", L"Amber glass", 2, 0x433C32, 0xFFB476},         {L"Firefly", L"Golden stars", 5, 0x191D27, 0xF8E591}};
inline constexpr int PaletteCount = int(std::size(palettes));
inline bool PaletteQuery(const std::wstring &q) { return q == L"theme" || q == L"themes"; }
inline void ApplyPalette(Model &m, int i) {
    if (i < 0 || i >= PaletteCount)
        return;
    const auto &look = palettes[i];
    m.SetLook(look.look);
    if (look.look == 3)
        m.SetPref(m.customBg, L"CustomBg", look.background);
    if (look.look == 2)
        m.SetPref(m.glassTint, L"GlassTint", look.background);
    m.SetAccent(1, look.accent);
    // Stay in the picker, so another theme or the previous theme can be selected immediately.
}
inline void PaletteGrid(PageCtx &p, bool embedded=false) {
    auto &m = p.m;
    auto &c = p.ui.C();
    auto r = p.area;
    int cols = Width(r) < 440 ? 2 : Width(r)<620?3:4;
    float top=embedded?0.f:80.f;
    int rows=(PaletteCount + cols - 1) / cols, first=0, last=PaletteCount;
    if (embedded) {
        // Keep swatches readable even on a narrow, high-DPI drawer.
        // The same gutters and type metrics as the swatches below. A narrow
        // window or wider font should change the page size, not clip a detail.
        float minCell=0;
        for(const auto& v:palettes)
            minCell=std::max(minCell,51.f+std::max(c.Measure(v.detail,Weight::Regular,10.5f),
                                                    c.Measure(v.name,Weight::Medium,14)));
        while(cols>1 && Width(r)/cols<minCell) --cols;
        constexpr float nav=30;
        rows=std::max(1,std::min(rows,(int)((Height(r)-nav)/64.f)));
        int fit=cols*rows, pages=(PaletteCount+fit-1)/fit;
        m.appearancePage=std::clamp(m.appearancePage-(int)std::round(p.ui.Wheel(r)),0,pages-1);
        const auto &t=p.shell;
        auto navY=r.bottom-nav+2;
        if (m.appearancePage>0 && w::Chip(p.ui,t,Ui::Id("palette.prev"),Rect(r.left+2,navY,64,26),L"Previous",false))
            --m.appearancePage,p.ui.Wake();
        if (m.appearancePage+1<pages && w::Chip(p.ui,t,Ui::Id("palette.next"),Rect(r.right-66,navY,64,26),L"Next",false))
            ++m.appearancePage,p.ui.Wake();
        c.Text(std::to_wstring(m.appearancePage+1)+L" / "+std::to_wstring(pages),Rect(r.left+72,navY,Width(r)-144,26),Weight::Regular,12,t.textDim,Align::Center);
        first=m.appearancePage*fit;last=std::min(PaletteCount,first+fit);r.bottom-=nav;
    } else {
        m.coveResultCols=cols;
        m.coveResult = std::clamp(m.coveResult - (int)std::round(p.ui.Wheel(r)), 0, PaletteCount - 1);
    }
    float w = Width(r) / cols, h = (Height(r) - top - 1) / rows;
    int picked=-1;
    for (int i = first; i < last; i++) {
        const auto &v = palettes[i];int at=i-first;
        auto box = Rect(r.left + at % cols * w + 2, r.top + top + at / cols * h + 2, w - 5, h - 5);
        auto hit = p.ui.Button(Ui::Id("cv.palette", i), box);
        p.ui.Name(v.name, v.detail);
        bool chosen = i == (embedded ? m.appearancePicked : m.coveResult);
        p.ui.Mark(Ui::Role::Toggle,chosen);
        float cx = box.left + 21, cy = (box.top + box.bottom) / 2;
        Color bg = Color::Rgb(v.background), accent = Color::Rgb(v.accent);
        c.Fill(box, 11, theme::Contrast() ? p.shell.card : bg);
        auto ink = theme::Contrast() ? p.shell.text : Color::Rgb(v.look == 1 ? 0x222426 : 0xFFFFFF);
        c.Stroke(box, 11, chosen ? accent : hit.hover ? ink.Alpha(.70f) : ink.Alpha(.22f), chosen ? 2.f : 1.f);
        c.Dot({cx, cy}, 7, theme::Contrast()?p.shell.accent:accent);
        const float offset=36, room=Width(box)-offset-8;
        if(embedded&&Height(box)>=48){
            c.Text(v.name, Rect(box.left + offset, cy-17, room, 20), Weight::Medium, 14, ink);
            c.Text(v.detail, Rect(box.left + offset, cy+4, room, 16), Weight::Regular, 10.5f, ink.Alpha(.76f));
        }else c.Text(v.name, Rect(box.left + offset, box.top, room, Height(box)), Weight::Medium, 14, ink);
        if(hit.clicked)picked=i;
    }
    // Render all swatches with a coherent theme before changing the model.
    // Applying in the loop used to omit every swatch after the clicked one.
    if(picked>=0){
        if(embedded){
            const auto& v=palettes[picked];
            m.PreviewAppearance(v.look,v.background,v.accent);
            m.appearancePicked=picked;
        }else {m.coveResult=picked;Submit(m);}
        p.ui.Wake();
    }
}
} // namespace cove
