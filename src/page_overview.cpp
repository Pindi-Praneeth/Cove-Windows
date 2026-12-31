#include <algorithm>
#include <cmath>
#include <cwchar>
#include <vector>

#include "battery.h"
#include "feeds.h"
#include "cove.h"
#include "glyphs.h"
#include "history.h"
#include "page_sheet.h"
#include "now_media_layout.h"
#include "pages.h"
#include "weather_credit.h"

namespace {

constexpr float kWxFullH = 150; // the weather card's full layout needs this height: its four lines end at 145
constexpr float kWxTopLine = 42; // a short card's temperature starts under its icon line
bool arranging = false; // drawn in the home editor: shown as they are, their own right clicks left alone
constexpr float kHomeGap = 12;
constexpr float kMinChart = 12; // a graph card shorter than this keeps its number and drops the line
constexpr float kTopRow = 166; // the first shelf's height in the legacy editor
constexpr int kTopCols = 4, kLowCols = 3, kSideCols = 4, kSideRowsMin = 2, kSideRowsMax = 24; // the right side: a shelf as high as the player, four across, two down (the calendar and the four switches), and one under it, three across (the graphs). a sidebar's one shelf grows down as far as its cards need
constexpr float kLowMinH = 60; // a panel shorter than this under the top shelf gets just the one
constexpr float kPickViewMin = 200; // the editor's gallery at least this high: past that it scrolls
float pickScroll = 0;
constexpr double kArmSecs = 4; // sign out, restart and shut down want a second click within this
constexpr double kNoRoomSecs = 2.5; // how long "no room" shows
int armed = -1; // the power card waiting for its second click
double armedAt = 0;
constexpr float kRemoveSize = 24, kRemoveInset = 6, kDragStart = 6; // a card being arranged
constexpr float kPickMinW = 220, kPickerMaxW = 1000, kPickerPad = 18, kPickerHeadH = 30, kPickerDoneW = 84; // the editor's gallery
constexpr float kBoardW = 588, kBoardH = 360; // the board before the page has been seen
int held = -1; // the spot being dragged
D2D1_POINT_2F heldGrab{};
int picked = -1, pickedRun = -1; // the spot clicked on the board: the gallery fills it
double noRoomAt = -10;
History homeHist; // the editor's undo

void Player(PageCtx& p, const D2D1_RECT_F& r) {
    Ui& ui = p.ui;
    Canvas& c = ui.C();
    const Theme& t = p.shell; // the home card wears the accent; album colors are for the media page and fullscreen
    const sys::Track& tr = p.m.track;
    bool has = p.m.hasTrack;
    if(Width(r)<1.f||Height(r)<1.f)return;
    w::Card(ui, t, r);
    if (p.coverBlur||p.coverBlurPrev) { // outgoing blur is decorative, never the thumbnail
        if(p.coverBlurPrev)c.Image(p.coverBlurPrev,r,22,.38f*(1.f-p.artFade));
        if(p.coverBlur)c.Image(p.coverBlur, r, 22, 0.38f * p.artFade);
        c.FillH(r, 22, t.veil.Alpha(0.20f), t.veil.Alpha(0.68f)); // wash toward bottom for text contrast
        c.StrokeV(r, 22, t.hairTop, t.hairBot, 1);
    } else {
        c.FillH(r, 22, t.accent.Alpha(0.10f), Color{0, 0, 0, 0}); // no art: faint accent wash
    }
    VizGlow(p, r, 0.8f, t);

    const auto layout=now_media::Arrange(Width(r),Height(r),true,p.m.contextualIsland);
    if(layout.art>0.f)FlipArt(p,Rect(r.left+layout.pad,r.top+layout.artTop,layout.art,layout.art),16,40);
    const float tx=r.left+layout.x,tw=layout.w;
    if(layout.statusH>0.f){
        const float ty=r.top+layout.statusTop;
        if(has){
            Color state=tr.playing?t.accentHi:t.textDim;
            const float badgeW=(std::min)(62.f,layout.statusW);
            if(badgeW>=44.f){
                c.Fill(Rect(tx,ty,badgeW,layout.statusH),8.5f,state.Alpha(.14f));
                c.Text(tr.playing?L"Playing":L"Paused",Rect(tx,ty,badgeW,layout.statusH),Weight::Medium,11,state,Align::Center);
            }
            if(layout.statusW>badgeW+44.f)c.Text(tr.app,Rect(tx+badgeW+8.f,ty,layout.statusW-badgeW-8.f,layout.statusH),Weight::Regular,11.5f,t.textDim);
        }else c.TextSp(L"MEDIA",Rect(tx,ty,layout.statusW,layout.statusH),Weight::Medium,10.5f,t.textDim,1.2f);
    }
    if(has&&layout.pinSize>0.f){
        if(w::IconBtn(ui,t,Ui::Id("ov.float"),{r.left+layout.pinX,r.top+layout.pinY},layout.pinSize,glyph::Window,14,true,cove::HasPin(0)))cove::TogglePin(p.m,0);
        ui.Name(cove::HasPin(0)?L"Unpin media widget":L"Pin media widget");
    }
    const std::wstring title=has?(tr.title.empty()?L"Untitled":tr.DisplayTitle()):L"Nothing playing";
    const float maxTitle=layout.titleH<20.f?15.f:18.f;
    const float titleSize=maxTitle;
    if(layout.titleH>0.f&&layout.titleW>0.f)c.Text(title,Rect(tx,r.top+layout.titleTop,layout.titleW,layout.titleH),Weight::Medium,titleSize,t.text,Align::Left,has?&tr.title:nullptr);
    if(layout.artistH>0.f&&layout.artistW>0.f)c.Text(has?tr.artist:L"Play something in any app",Rect(tx,r.top+layout.artistTop,layout.artistW,layout.artistH),Weight::Regular,layout.artistH<16.f?11.5f:13.f,t.textDim);

    if(layout.playSize>0.f){
        const float cy=r.top+layout.controlsTop+layout.playSize*.5f;
        const Theme ct=theme::Lift(t);
        if(w::IconBtn(ui,ct,Ui::Id("ov.prev"),{r.left+layout.prevX,cy},layout.sideSize,glyph::Prev,layout.sideSize*.63f,has&&tr.canPrev))p.m.media.Previous();
        if(w::PlayBtn(ui,ct,Ui::Id("ov.play"),{r.left+layout.playX,cy},layout.playSize,has&&tr.playing,has))p.m.media.TogglePlay();
        if(w::IconBtn(ui,ct,Ui::Id("ov.next"),{r.left+layout.nextX,cy},layout.sideSize,glyph::Next,layout.sideSize*.63f,has&&tr.canNext))p.m.media.Next();
    }

    if (layout.seekH>0.f) { // persistent geometry, even for unknown or non-seekable media
        float y=r.top+layout.seekTop+layout.seekH*.5f,x1=tx+tw;
        const D2D1_RECT_F seekRect={tx,y-layout.seekH*.5f,x1,y+layout.seekH*.5f};
        static float preview = -1; // drag preview, committed on release like the media page
        static uint64_t previewRecording=0;
        static bool cancelled=false;
        uint32_t id = Ui::Id("ov.seek");
        const bool known=has&&tr.duration>0, enabled=known&&tr.canSeek;
        const bool changed=previewRecording!=tr.recordingId;
        if((!enabled||changed)&&ui.IsActive(id))cancelled=true;
        if(!enabled||changed)preview=-1;
        previewRecording=tr.recordingId;
        float f = preview >= 0 ? preview : known ? (float)tr.Progress() : 0;
        bool moved = enabled && ui.Slider(id, seekRect, f, false);
        if(cancelled)moved=false,f=known?static_cast<float>(tr.Progress()):0.f;
        if (moved) preview = f; // a tall grab zone around the thin line
        if (enabled&&!cancelled&&((ui.IsActive(id) && ui.In().released) || (moved && !ui.IsActive(id)))) { // the keyboard's step at once
            p.m.media.Seek(f);
            preview = -1;
        }
        if (!ui.IsActive(id)) preview = -1,cancelled=false;
        float grow = ui.Smooth(id + 1, enabled&&(ui.IsActive(id) || Inside(seekRect, ui.In().mouse)) ? 1.0f : 0, 16);
        float thick = 3 + 2 * grow; // line thickens under the mouse, a knob shows where it is
        c.Line({tx, y}, {x1, y}, t.track.Alpha(enabled?1.f:.85f), thick);
        if (known&&f > 0.002f) c.Line({tx, y}, {tx + (x1 - tx) * f, y}, t.accent.Alpha(enabled?1.f:.45f), thick); // skip near-zero, avoids stray cap dot
        if (enabled&&grow > 0.01f) c.Dot({w::ThumbAt(tx, x1, 5.5f, f), y}, 5.5f * grow, t.accentHi);
    }
    Ui::Hit card = ui.Button(Ui::Id("ov.card"), r); // last, so the buttons and the bar above keep their own clicks
    float lift = ui.Smooth(Ui::Id("ov.card", 1), card.hover ? 1.0f : 0, w::kCardHoverEase);
    if (lift > 0.01f) c.Stroke(r, 22, t.accent.Alpha(0.30f * lift), 1.5f); // the whole card is a way to the media page
    if (card.clicked) p.wantPage = 1; // the media page
}

void WxCard(PageCtx& p, const D2D1_RECT_F& r) {
    Ui& ui = p.ui;
    Canvas& c = ui.C();
    const Theme& t = p.shell;
    const sys::Wx& wx = p.m.wx;
    w::Card(ui, t, r);
    const bool attributed=p.m.WeatherOn() && wx.valid;
    if (attributed) weather_credit::Link(ui, Ui::Id("ov.weather.credit"), Rect(r.left+12,r.bottom-16,Width(r)-24,14), t.textDim, !arranging,10.f,Align::Right);
    Ui::Hit open = ui.Button(Ui::Id("ov.wx"), attributed ? D2D1_RECT_F{r.left,r.top,r.right,r.bottom-16} : r); // the card opens the calendar
    float lift = ui.Smooth(Ui::Id("ov.wx", 1), open.hover ? 1.0f : 0, w::kCardHoverEase);
    if (lift > 0.01f) c.Stroke(r, 22, t.accent.Alpha(0.30f * lift), 1.5f);
    if (open.clicked) p.m.OpenCal();
    if (!p.m.WeatherOn() || !wx.valid) { // no weather yet: show date instead
        SYSTEMTIME st;
        GetLocalTime(&st);
        wchar_t day[64] = {}, date[64] = {};
        GetDateFormatEx(LOCALE_NAME_USER_DEFAULT, 0, &st, L"dddd", day, 64, nullptr); // locale-aware day name
        GetDateFormatEx(LOCALE_NAME_USER_DEFAULT, 0, &st, L"d MMMM", date, 64, nullptr);
        c.TextSp(fmt::Upper(day), Rect(r.left + 18, r.top + 20, 160, 16), Weight::Medium, 10.5f, t.accent, 1.4f);
        bool compact = Height(r) < 140; // sidebar tile: smaller date, no status line
        float room = Width(r) - 28, size = (std::min)(compact ? 28.0f : 34.0f, room / ((float)wcslen(date) * 0.50f)); // thin digits ~half an em wide: long dates shrink to fit
        c.Text(date, Rect(r.left + 16, r.top + 44, room + 8, 50), Weight::Thin, (std::max)(size, 16.0f), t.text);
        if (!compact)
            c.Text(p.m.WeatherOn() ? L"Fetching weather…" : L"Weather is off", Rect(r.left + 18, r.top + 118, 160, 18), Weight::Light, 12, t.textDim);
        return;
    }
    if (Height(r) < kWxFullH+16) { // a short card, the sidebar's: the icon and the sky on one line, the temperature sized to what's left under them
        c.Icon(fmt::WxIcon(wx.code, wx.isDay), {r.left + 28, r.top + 28}, 24, t.accent, true);
        c.Text(fmt::WxText(wx.code), Rect(r.left + 48, r.top + 19, Width(r) - 62, 18), Weight::Regular, 12.5f, t.textDim);
        float room = (std::max)(1.f,Height(r) - kWxTopLine - 22), fs = (std::min)(52.0f, room * 0.82f);
        c.Text(fmt::Temp(wx.tempC, (p.m.fahr != 0)), Rect(r.left + 14, r.top + kWxTopLine, Width(r) - 24, room), Weight::Thin, fs, t.text);
        return;
    }
    c.Icon(fmt::WxIcon(wx.code, wx.isDay), {r.left + 32, r.top + 34}, 30, t.accent, true); // day/night icon variant
    bool clock = Height(r) >= 120 && Width(r) >= 170; // room for the stacked clock in the card's empty right strip
    wchar_t fmt24[4] = {};
    bool h24 = GetLocaleInfoEx(LOCALE_NAME_USER_DEFAULT, LOCALE_ITIME, fmt24, 4) > 0 && fmt24[0] == L'1'; // the user's 12/24 hour choice
    if (clock) {
        SYSTEMTIME st;
        GetLocalTime(&st);
        int hour = h24 ? st.wHour : (st.wHour + 11) % 12 + 1;
        wchar_t hh[4], mm[4];
        swprintf_s(hh, L"%02d", hour);
        swprintf_s(mm, L"%02d", st.wMinute);
        float fs = (std::min)(Height(r) * 0.36f, 58.0f), lh = fs * 1.3f, cw = fs * 1.6f, right = r.right - 14; // two lines as one block
        float mid = (r.top + r.bottom) / 2, step = fs * 0.47f; // lines hug the card's middle, not its edges
        c.Text(hh, Rect(right - cw, mid - step - lh / 2, cw, lh), Weight::Thin, fs, t.text, Align::Right);
        c.Text(mm, Rect(right - cw, mid + step - lh / 2, cw, lh), Weight::Thin, fs, t.accent, Align::Right);
    }
    float textW = clock ? Width(r) - (std::min)(Height(r) * 0.36f, 58.0f) * 1.25f - 26 : 162; // weather keeps left of the clock
    c.Text(fmt::Temp(wx.tempC, (p.m.fahr != 0)), Rect(r.left + 14, r.top + 52, textW + 8, 62), Weight::Thin, 52, t.text);
    std::wstring now = fmt::WxText(wx.code);
    if (wx.feelsC > sys::kNoTemp) { // in words only where they fit whole
        std::wstring both = now + L", feels " + fmt::Temp(wx.feelsC, (p.m.fahr != 0));
        if (c.Measure(both, Weight::Regular, 13) <= textW) now = both;
    }
    c.Text(now, Rect(r.left + 18, r.top + 110, textW, 18), Weight::Regular, 13, t.text);
    std::wstring soon = sys::WxSoon(wx, h24); // rain on its way matters more than where you are
    std::wstring sub = !soon.empty() ? soon : clock ? wx.place : wx.place + L"  ·  " + fmt::Temp(wx.highC, (p.m.fahr != 0)) + L" / " + fmt::Temp(wx.lowC, (p.m.fahr != 0)); // place · hi / lo
    c.Text(sub, Rect(r.left + 18, r.top + 129, textW, 16), Weight::Light, 11.5f, t.textDim);
}

void SwitchTile(PageCtx& p, int id, const D2D1_RECT_F& r) { // wi-fi, bluetooth, the battery or the output, the mic
    Ui& ui = p.ui;
    const Theme& t = p.shell;
    Model& m = p.m;
    if (id == Model::kHmWifi) {
        const bool here = m.radios.HasWifi() || m.net.wifiLink; // some drivers list no radio at all, though the pc is on wi-fi
        const bool wifi = m.radios.WifiOn() || m.net.wifiLink;
        std::wstring wifiTxt = !here ? L"Unavailable" : !wifi ? L"Off" : !m.net.ssid.empty() ? m.net.ssid : m.net.wifiLink ? L"Connected" : L"On"; // ssid when connected
        if (w::Tile(ui, t, Ui::Id("tg.wifi"), r, wifi ? glyph::Wifi : glyph::WifiOff, L"Wi-Fi", wifiTxt, wifi, here) && m.radios.HasWifi()) m.radios.SetWifi(!wifi);
        if (here && !arranging) {
            if (ui.RClick(r)) m.OpenWifi(); // right click: network picker
        }
    } else if (id == Model::kHmBt) {
        bool bt = m.radios.BtOn();
        if (w::Tile(ui, t, Ui::Id("tg.bt"), r, bt ? glyph::Bluetooth : glyph::BluetoothOff, L"Bluetooth",
                    m.radios.HasBt() ? (m.share.Active() ? L"Sharing audio" : bt ? L"On" : L"Off") : L"Unavailable", bt, m.radios.HasBt()))
            m.radios.SetBt(!bt);
        if (m.radios.HasBt() && !arranging) {
            if (ui.RClick(r)) m.OpenBt(); // right click: device menu
        }
    } else if (id == Model::kHmPower && m.portable) { // laptop: the battery and power mode
        static const wchar_t* kModes[] = {L"Efficiency", L"Balanced", L"Performance"};
        static const int kModeIcons[] = {glyph::Eco, glyph::Balance, glyph::Bolt};
        int mode = m.pwrMode;
        std::wstring bat = m.batPct >= 0 ? std::to_wstring(m.batPct) + L"%" : L"Power"; // the battery is the title on a laptop
        std::wstring sub = m.charging ? L"Charging" : mode >= 0 ? kModes[mode] : L"Unavailable"; // the icon still shows the mode
        if (w::Tile(ui, t, Ui::Id("tg.power"), r, mode >= 0 ? kModeIcons[mode] : glyph::Bolt, bat.c_str(), sub, mode == 2, mode >= 0)) // lit only in perf
            m.CyclePower();
    } else if (id == Model::kHmPower) { // desktop: the output device
        const sys::OutDev* current = nullptr;
        for (const auto& d : m.outs)
            if (d.id == m.outId) current = &d;
        bool phones = current && current->headphones;
        if (w::Tile(ui, t, Ui::Id("tg.output"), r, phones ? glyph::Headphones : glyph::Speaker, L"Output", current ? current->name : L"No device", false, m.outs.size() > 1)) // cycling needs 2+ devices
            m.CycleOut();
    } else {
        bool live = m.mic.Ready() && !m.micMuted; // lit when mic open
        if (w::Tile(ui, t, Ui::Id("tg.mic"), r, live ? glyph::Mic : glyph::MicOff, L"Mic", !m.mic.Ready() ? L"None" : live ? L"Live" : L"Muted", live, m.mic.Ready()))
            m.ToggleMic();
    }
}

void Stat(PageCtx& p, const D2D1_RECT_F& r, const wchar_t* label, const std::wstring& value,
              const Hist& h, float maxV, int page) { // page: where a click on the card goes
    Ui& ui = p.ui;
    Canvas& c = ui.C();
    const Theme& t = p.shell;
    w::Card(ui, t, r, 20);
    uint32_t id = Ui::Id("ov.stat", page * 8 + (int)label[0]);
    Ui::Hit hit = ui.Button(id, r);
    float lift = ui.Smooth(id + 1, hit.hover ? 1.0f : 0, w::kCardHoverEase);
    if (lift > 0.01f) c.Stroke(r, 20, t.accent.Alpha(0.30f * lift), 1.5f); // the card is a way to its page
    if (hit.clicked) p.wantPage = page;
    c.TextSp(label, Rect(r.left + 14, r.top + 14, Width(r) - 28, 14), Weight::Medium, 10, t.textLow, 1.4f);
    bool high = page == 2 && h.Last() >= 0.90f;
    c.Text(value, Rect(r.left + 13, r.top + 30, Width(r) - 26, 30), high ? Weight::Medium : Weight::Regular, 21, high ? t.accentHi : t.text);
    D2D1_RECT_F chart = {r.left + 1, (std::max)(r.bottom - 58, r.top + 62), r.right - 1, r.bottom - 10}; // sparkline in the bottom 48px, never over the value
    D2D1_ROUNDED_RECT card = D2D1::RoundedRect(Inset(r, 1, 1), 19, 19); // inside the card's rounded corners, not its square bounds: the graph runs edge to edge
    if (Height(chart) >= kMinChart) w::Spark(c, chart, h.Values(), h.Version(), maxV, high ? t.accentHi : t.accent.Mix(t.textDim, 0.45f), false, &card); // cut to the card once per sample: a masked layer every frame cost more than the rest of the page
}

void PowerCard(PageCtx& p, int id, const D2D1_RECT_F& r) { // lock and sleep at a click; the ones that end the session ask for a second
    Ui& ui = p.ui;
    static const int kGlyphs[] = {glyph::Lock, glyph::Sleep, glyph::SignOut, glyph::Restart, glyph::Power};
    static void (*const kRun[])() = {sys::power::Lock, sys::power::Sleep, sys::power::SignOut, sys::power::Restart, sys::power::Shutdown};
    int k = (std::clamp)(id - Model::kHmLock, 0, (int)std::size(kRun) - 1);
    bool twice = id >= Model::kHmSignOut, primed = armed == id && ui.Now() - armedAt < kArmSecs;
    if (primed) ui.KeepAlive(); // its words go back once the wait is over
    const wchar_t* detail = primed ? L"Click again" : twice ? L"Click twice" : L"Click";
    if (!w::Tile(ui, p.shell, Ui::Id("hm.power", id), r, kGlyphs[k], p.m.HomeName(id), detail, primed)) return;
    if (twice && !primed) {
        armed = id, armedAt = ui.Now();
        return;
    }
    armed = -1;
    p.wantClose = true; // the panel goes before the pc does
    kRun[k]();
}

void HomeCard(PageCtx& p, int id, const D2D1_RECT_F& r) {
    Model& m = p.m;
    if (id == Model::kHmCpu) Stat(p, r, L"CPU", w::Pct(m.cpuHist.Last()), m.cpuHist, 1, 2); // the system page, with the processes
    else if (id == Model::kHmMem) Stat(p, r, L"MEMORY", w::Pct(m.ramHist.Last()), m.ramHist, 1, 2);
    else if (id == Model::kHmDown) Stat(p, r, L"DOWNLOAD", fmt::Rate(m.downHist.Last()), m.downHist, (std::max)(m.downHist.Max(), 64.0f * 1024), 3); // 64 KB/s floor keeps an idle graph flat
    else if (id == Model::kHmWeather) WxCard(p, r);
    else if (id >= Model::kHmWifi) SwitchTile(p, id, r);
    else if (id >= Model::kHmLock) PowerCard(p, id, r);
    else Tile(p, id, r);
}

struct Shelf { // a band of the right side and its cells
    D2D1_RECT_F r{};
    int cols = 1, rows = 1;
    D2D1_RECT_F Cell(int cx, int cy, int w, int h) const {
        float cw = (Width(r) - kHomeGap * (cols - 1)) / cols, ch = (Height(r) - kHomeGap * (rows - 1)) / rows;
        return Rect(r.left + cx * (cw + kHomeGap), r.top + cy * (ch + kHomeGap), w * cw + (w - 1) * kHomeGap, h * ch + (h - 1) * kHomeGap);
    }
};
using HomeGrid = std::vector<Shelf>;

int SpanW(int size) { return size == Model::kHsWide || size == Model::kHsLarge ? 2 : 1; }
int SpanH(int size) { return size == Model::kHsTall || size == Model::kHsLarge ? 2 : 1; }
bool Placed(const D2D1_RECT_F& r) { return r.right > r.left; }

std::vector<D2D1_RECT_F> Pack(const HomeGrid& g, const std::vector<Model::HomeCard>& cards, int* used = nullptr) { // each the first room it fits, shelf by shelf, row by row; empty where none is left
    std::vector<std::vector<uint8_t>> taken;
    for (const Shelf& sh : g) taken.emplace_back((size_t)sh.cols * sh.rows);
    std::vector<D2D1_RECT_F> out;
    int deepest = 0;
    for (const Model::HomeCard& c : cards) {
        D2D1_RECT_F at{};
        for (size_t k = 0; k < g.size() && !Placed(at); ++k) {
            const Shelf& sh = g[k];
            int w = (std::min)(SpanW(c.size), sh.cols), h = (std::min)(SpanH(c.size), sh.rows); // a one-row shelf: every card its full height
            for (int y = 0; y + h <= sh.rows && !Placed(at); ++y)
                for (int x = 0; x + w <= sh.cols && !Placed(at); ++x) {
                    bool open = true;
                    for (int yy = y; yy < y + h && open; ++yy)
                        for (int xx = x; xx < x + w && open; ++xx) open = !taken[k][(size_t)yy * sh.cols + xx];
                    if (!open) continue;
                    for (int yy = y; yy < y + h; ++yy)
                        for (int xx = x; xx < x + w; ++xx) taken[k][(size_t)yy * sh.cols + xx] = 1;
                    at = sh.Cell(x, y, w, h);
                    if (k == 0) deepest = (std::max)(deepest, y + h);
                }
        }
        out.push_back(at);
    }
    if (used) *used = deepest;
    return out;
}

HomeGrid GridFor(const D2D1_RECT_F& area, bool tall, const std::vector<Model::HomeCard>& cards) {
    if (tall) { // a sidebar: one shelf four across, as many rows as the cards need
        int used = 0;
        Pack({Shelf{area, kSideCols, kSideRowsMax}}, cards, &used);
        return {Shelf{area, kSideCols, (std::max)(used, kSideRowsMin)}};
    }
    if (Height(area) - kTopRow - kHomeGap < kLowMinH) return {Shelf{area, kTopCols, 2}};
    return {Shelf{Rect(area.left, area.top, Width(area), kTopRow), kTopCols, 2}, Shelf{Rect(area.left, area.top + kTopRow + kHomeGap, Width(area), Height(area) - kTopRow - kHomeGap), kLowCols, 1}};
}

int IndexOf(const std::vector<Model::HomeCard>& v, int id) {
    for (size_t i = 0; i < v.size(); ++i)
        if (v[i].id == id) return (int)i;
    return -1;
}

bool Filled(const Model& m, const Model::HomeCard& c) { return m.HomeHere(c.id); } // a card this pc can show; anything else leaves its spot empty

void EmptySpot(Ui& ui, const Theme& t, const D2D1_RECT_F& r, bool hover) { // a spot with nothing in it, in the editor
    Canvas& c = ui.C();
    c.Fill(r, 18, t.track.Alpha(hover ? 0.45f : 0.25f));
    c.Stroke(r, 18, t.textLow.Alpha(0.35f), 1);
    c.Icon(glyph::Add, {(r.left + r.right) / 2, (r.top + r.bottom) / 2}, 20, t.textDim);
}

void HomeBoard(PageCtx& p, const D2D1_RECT_F& box) { // the spots as the page has them: click one to fill it from below, drag one onto another to swap them, the x empties it
    Ui& ui = p.ui;
    Canvas& c = ui.C();
    const Theme& t = p.shell;
    Model& m = p.m;
    const Input& in = ui.In();
    std::vector<Model::HomeCard> spots = m.home;
    std::vector<D2D1_RECT_F> at = Pack(GridFor(box, m.homeTall, spots), spots);
    arranging = true;
    int removed = -1, over = -1;
    for (size_t i = 0; i < spots.size(); ++i) {
        const D2D1_RECT_F& r = at[i];
        if (!Placed(r)) continue;
        int slot = (int)i;
        if (slot != held && Inside(r, in.mouse)) over = slot;
        if (slot == held) continue; // drawn last, on top of the rest
        bool filled = Filled(m, spots[i]), hot = held < 0 && Inside(r, in.mouse);
        D2D1_POINT_2F corner = {r.right - kRemoveInset - kRemoveSize / 2, r.top + kRemoveInset + kRemoveSize / 2};
        Ui::Hit xh = hot && filled ? ui.Button(Ui::Id("hm.st.remove", slot), Rect(corner.x - kRemoveSize / 2, corner.y - kRemoveSize / 2, kRemoveSize, kRemoveSize)) : Ui::Hit{}; // these first: the first button under a press takes it, so the card's own never fires
        if (hot && filled) ui.Name(std::wstring(L"Remove ") + m.HomeName(spots[i].id));
        uint32_t body = Ui::Id("hm.st.body", slot);
        Ui::Hit bh = ui.Button(body, r);
        ui.NoStop();
        ui.Name(filled ? std::wstring(m.HomeName(spots[i].id)) : std::wstring(L"Empty spot"));
        if (filled) HomeCard(p, spots[i].id, r);
        else EmptySpot(ui, t, r, hot);
        if (picked == slot) c.Stroke(Inset(r, -3, -3), 21, t.accent, 2.5f); // the spot the gallery fills
        else if (hot) c.Stroke(r, 18, t.accent.Alpha(0.7f), 1.5f);
        if (hot && filled) {
            c.Dot(corner, kRemoveSize / 2, xh.hover ? sheet::kDanger : t.bg.Alpha(0.92f));
            c.Icon(glyph::Close, corner, 13, xh.hover ? Color{1, 1, 1, 1} : t.text);
        }
        if (xh.clicked) removed = slot;
        else if (bh.clicked) picked = picked == slot ? -1 : slot;
        if (filled && held < 0 && ui.IsActive(body) && in.down && std::hypot(in.mouse.x - in.pressPos.x, in.mouse.y - in.pressPos.y) > kDragStart) { // picked up
            held = slot;
            heldGrab = {in.pressPos.x - r.left, in.pressPos.y - r.top};
        }
    }
    if (held >= 0 && held < (int)spots.size()) { // it follows the mouse; let go on another spot and the two swap what's in them, each spot keeping its shape
        ui.Wake();
        if (over >= 0) c.Stroke(Inset(at[(size_t)over], -3, -3), 21, t.accent, 2.5f); // where it would go
        const D2D1_RECT_F& spot = at[(size_t)held];
        D2D1_RECT_F r = Rect(in.mouse.x - heldGrab.x, in.mouse.y - heldGrab.y, Width(spot), Height(spot));
        c.Glow({(r.left + r.right) / 2, (r.top + r.bottom) / 2 + 8}, Width(r) * 0.75f, Height(r) * 0.75f, Color{0, 0, 0, 0.45f});
        ui.Button(Ui::Id("hm.st.body", held), r); // the press stays with it
        ui.NoStop();
        HomeCard(p, spots[(size_t)held].id, r);
        c.Stroke(r, 18, t.accent, 1.8f);
        if (!in.down) { // let go
            if (over >= 0) {
                std::swap(spots[(size_t)held].id, spots[(size_t)over].id);
                m.SetHome(spots);
            }
            held = -1, picked = -1;
        }
    }
    arranging = false;
    if (removed >= 0) {
        spots[(size_t)removed].id = -1;
        m.SetHome(spots);
        if (picked == removed) picked = -1;
    }
}

void HomePicker(PageCtx& p, const D2D1_RECT_F& panel, const std::vector<int>& here, int cols) { // every card this pc can show: a tap fills the picked spot, or the first empty one, or takes it off
    Ui& ui = p.ui;
    Canvas& c = ui.C();
    const Theme& t = p.shell;
    Model& m = p.m;
    D2D1_RECT_F a = Inset(panel, kPickerPad, kPickerPad);
    float resetX = a.right - kPickerDoneW - 8 - history::kResetW, histX = resetX - 8 - history::kW;
    bool noRoom = ui.Now() - noRoomAt < kNoRoomSecs;
    if (noRoom) ui.KeepAlive();
    const wchar_t* head = noRoom ? L"Every spot is taken: click one on the board to change it" : picked >= 0 ? L"Pick a card for that spot" : L"Home cards";
    c.Text(head, Rect(a.left + 2, a.top, histX - a.left - 10, kPickerHeadH), Weight::Semi, noRoom || picked >= 0 ? 13.0f : 15.0f, noRoom ? t.accentHi : t.text);
    if (sheet::Act(ui, t, Ui::Id("hm.st.done"), Rect(a.right - kPickerDoneW, a.top, kPickerDoneW, kPickerHeadH), L"Done", true, false, true)) p.wantClose = true;
    auto load = [&](const History::Snap& snap) {
        std::vector<Model::HomeCard> v;
        for (float f : snap) v.push_back({(int)f - 1, Model::kHsSmall}); // stored one up: an empty spot is 0
        m.SetHome(v);
    };
    if (sheet::Act(ui, t, Ui::Id("hm.st.reset"), Rect(resetX, a.top, history::kResetW, kPickerHeadH), L"Reset", false, false, !(m.home == Model::DefaultHome()))) m.SetHome(Model::DefaultHome()), picked = -1; // undo brings it back
    int go = history::Buttons(ui, t, "hm.st.hist", histX, a.top + kPickerHeadH / 2, homeHist, true);
    if (go < 0) load(homeHist.Undo());
    else if (go > 0) load(homeHist.Redo());
    D2D1_RECT_F view = {a.left, a.top + kPickerHeadH + kPickerPad / 2, a.right, panel.bottom - 4};
    float cw = (Width(a) - (cols - 1) * sheet::kPickGap) / cols;
    int rows = ((int)here.size() + cols - 1) / cols;
    float content = rows * (sheet::kPickH + sheet::kPickGap);
    float scroll = sheet::Scroll(ui, "hm.st.scroll", pickScroll, view, content);
    std::vector<Model::HomeCard> spots = m.home;
    int toggle = -1;
    c.PushClip(view);
    for (int i = 0; i < (int)here.size(); ++i) {
        int id = here[(size_t)i];
        float y = view.top + (i / cols) * (sheet::kPickH + sheet::kPickGap) - scroll;
        if (y + sheet::kPickH < view.top || y > view.bottom) continue; // out of view: not drawn, not hit
        D2D1_RECT_F card = Rect(a.left + (i % cols) * (cw + sheet::kPickGap), y, cw, sheet::kPickH);
        if (sheet::PickCard(ui, t, Ui::Id("hm.st.pick", id), card, m.HomeGlyph(id), m.HomeName(id), m.HomeAbout(id), IndexOf(spots, id) >= 0)) toggle = id;
    }
    c.PopClip();
    sheet::FadesIn(ui,t.cardHi,"hm.st.scroll",view,scroll,content);
    if (toggle < 0) return;
    int was = IndexOf(spots, toggle);
    if (picked >= 0 && picked < (int)spots.size()) { // into the picked spot; one already on the board trades places with what was there
        if (was == picked) spots[(size_t)picked].id = -1;
        else {
            if (was >= 0) spots[(size_t)was].id = spots[(size_t)picked].id;
            spots[(size_t)picked].id = toggle;
        }
        picked = -1;
    } else if (was >= 0) {
        spots[(size_t)was].id = -1; // nothing picked: a tap takes it off
    } else {
        int open = IndexOf(spots, -1);
        if (open < 0) return void(noRoomAt = ui.Now());
        spots[(size_t)open].id = toggle;
    }
    m.SetHome(spots);
}
}

// The dashboard is a live workspace, not another copy of Now or Controls.
void DrawHome(PageCtx& p) {
    auto& m=p.m; auto& c=p.ui.C(); const auto& t=p.shell; const auto a=p.area;
    auto chip=[&](int id,D2D1_RECT_F r,const std::wstring& label,bool on=false){
        bool hit=w::Chip(p.ui,t,Ui::Id("dash.action",id),r,label,on);p.ui.Name(label);return hit;
    };
    const auto& usageView=feeds::ScreenTime();
    auto durationText=[](int seconds){
        return seconds<60 ? std::to_wstring(seconds)+L" s" : std::to_wstring(seconds/60)+L" min";
    };
    if(m.dashboardTime){
        if(chip(41,Rect(a.right-72,a.top,72,26),L"Back")){
            m.dashboardTime=m.confirmTimeClear=false;p.ui.Wake();return;
        }
        c.Text(L"Screen Time",Rect(a.left,a.top,Width(a)-80,26),Weight::Semi,18,t.text);
        auto line=[&](float y,const std::wstring& text){
            c.Text(text,Rect(a.left,a.top+y,Width(a),21),Weight::Regular,12,t.textDim);
        };
        if(m.confirmTimeClear){
            line(34,L"Turn off and erase saved daily totals?");
            line(56,L"Old hourly history stays untouched.");
            if(chip(43,Rect(a.left,a.top+90,96,28),L"Cancel"))m.confirmTimeClear=false;
            if(chip(45,Rect(a.left+104,a.top+90,126,28),L"Confirm clear")){
                m.confirmTimeClear=false;
                feeds::ScreenCommand(feeds::ScreenAction::Clear);
            }
        } else if(!usageView.enabled){
            line(32,L"Off · estimate active time by app name.");
            line(54,L"Encrypted local totals. Opt in each launch.");
            line(76,usageView.issue?usageView.issue:L"Start fresh never replaces saved data.");
            if(chip(42,Rect(a.left,a.top+101,106,27),L"Start fresh",true))
                feeds::ScreenCommand(feeds::ScreenAction::Fresh);
            if(chip(46,Rect(a.left+112,a.top+101,130,27),L"Continue saved"))
                feeds::ScreenCommand(feeds::ScreenAction::ContinueSaved);
            if(chip(44,Rect(a.left,a.top+133,128,25),L"Clear saved…"))m.confirmTimeClear=true;
        } else {
            line(32,L"Today ~"+durationText(usageView.today)+L"   ·   7 days ~"+durationText(usageView.week));
            line(55,usageView.paused?L"Paused":usageView.unavailable?L"Reading unavailable":
                usageView.apps.empty()?L"Waiting for active use":usageView.apps.front().app+L"   "+durationText(usageView.apps.front().seconds));
            line(78,usageView.issue?usageView.issue:L"Saved locally · pauses on exit");
            if(chip(43,Rect(a.left,a.top+108,98,28),usageView.paused?L"Resume":L"Pause"))
                feeds::ScreenCommand(usageView.paused?feeds::ScreenAction::Resume:feeds::ScreenAction::Pause);
            if(chip(44,Rect(a.left+104,a.top+108,126,28),L"Off and clear"))m.confirmTimeClear=true;
        }
        return;
    }
    // The editor stays inside the dashboard's original shell. No fullscreen
    // studio or implicit switch to a different saved board.
    if(m.dashboardEdit){
        c.Text(Width(a)>=440.f?L"Dashboard layout":L"Layout",Rect(a.left+4,a.top,Width(a)-92,32),Weight::Semi,21,t.text);
        if(chip(0,Rect(a.right-80,a.top,80,28),L"Done",true)){m.dashboardEdit=false;p.ui.Wake();return;}
        // All five sections share one editor; the header and footer stay fixed.
        // Short/narrow drawers scroll rather than clipping or squeezing rows.
        struct Choice{const wchar_t* name;int icon,first,count,extra;const wchar_t* description;};
        const Choice choices[]={
            {L"Resource Spotlight",glyph::Cpu,0,0,sys::dashboard::Spotlight,L"Top CPU and memory consumers"},
            {L"Attention",glyph::Bell,0,0,sys::dashboard::Attention,L"Memory, storage and battery warnings"},
            {L"System trends",glyph::Cpu,0,4,0,L"Four charts"},
            {L"Session insight",glyph::Timer,3,2,0,L""},
            {L"Device readiness",glyph::Battery,5,2,0,L""}};
        const wchar_t* const detailNames[]={L"CPU",L"Memory",L"Network",L"Activity",L"Task progress",L"Power",L"Storage"};
        const D2D1_RECT_F view={a.left+2,a.top+40,a.right-2,a.bottom-39};
        if(Height(view)<24.f||Width(view)<120.f)return;
        const float w=(std::min)(520.f,(std::max)(0.f,Width(view)-15.f)),x=view.left+(Width(view)-15.f-w)/2;
        const bool inlineChoices=w>=480.f;
        const float rowHeight=inlineChoices?50.f:62.f,extraHeight=inlineChoices?50.f:54.f;
        const float content=2*extraHeight+3*rowHeight+4*8.f;
        static float editScroll=0;
        static int editVisit=-1;
        if(editVisit!=m.pageVisit){editVisit=m.pageVisit;editScroll=0;p.ui.Snap(Ui::Id("dash.edit.scroll"),0);}
        const float off=sheet::Scroll(p.ui,"dash.edit.scroll",editScroll,view,content);
        float y=view.top-off;
        const bool priorBlock=p.ui.Blocked();
        c.PushClip(view);
        for(int i=0;i<5;++i){
            const auto& choice=choices[i];
            const bool extra=choice.extra!=0;
            const int section=i-2;
            const float h=extra?extraHeight:rowHeight;
            const auto box=Rect(x,y,w,h);y+=h+8.f;
            if(box.bottom<=view.top||box.top>=view.bottom)continue;
            const bool on=extra?(m.dashboardExtras&choice.extra)!=0:(m.dashboardMask&(1<<section))!=0;
            p.ui.Block(priorBlock||box.top<view.top||box.bottom>view.bottom);
            c.Fill(box,10,on?t.accent.Alpha(.06f):t.card);
            c.Stroke(box,10,on?t.accent.Alpha(.30f):t.hairTop,1);
            auto row=inlineChoices?Rect(box.left+8,box.top+10,extra?210.f:170.f,30)
                                  :Rect(box.left+8,box.top+3,Width(box)-16,26);
            auto hit=p.ui.Button(Ui::Id(extra?"dash.extra":"dash.section",extra?choice.extra:section),row);
            p.ui.Mark(Ui::Role::Toggle,on);p.ui.Name(choice.name,choice.description);
            c.Icon(choice.icon,{row.left+12,(row.top+row.bottom)/2},16,on?t.accentHi:t.textDim);
            c.Text(choice.name,Rect(row.left+25,row.top,Width(row)-50,26),Weight::Medium,13,t.text);
            c.Icon(on?glyph::BoxOn:glyph::Box,{row.right-12,(row.top+row.bottom)/2},17,on?t.accentHi:t.textDim);
            if(extra){
                if(hit.clicked)m.SetPref(m.dashboardExtras,L"CoveDashboardExtras",m.dashboardExtras^choice.extra);
                auto detail=inlineChoices?Rect(box.left+226,box.top+9,Width(box)-236,32)
                                         :Rect(box.left+33,box.top+28,Width(box)-43,20);
                c.Text(choice.description,detail,Weight::Regular,11.5f,t.textDim);
                continue;
            }
            if(hit.clicked){const int next=m.dashboardMask^(1<<section);if(next)m.SetPref(m.dashboardMask,L"CoveDashboardSections",next);}
            const float startX=inlineChoices?box.left+184.f:box.left+8.f;
            const float startY=inlineChoices?box.top+10.f:box.top+32.f;
            const float cw=(box.right-8.f-startX-(choice.count-1)*4.f)/choice.count;
            if(section==0){
                using namespace cove::trends;
                const wchar_t* labels[]={L"CPU",L"RAM",L"GPU",L"Disk",L"Net"};
                const int count=VisibleCount(m.dashboardDetails);
                const float cell=(box.right-8.f-startX-count*4.f)/(count+1);
                for(int j=0;j<count;++j){
                    const int k=Slot(m.dashboardTrends,j);
                    if(chip(120+j,Rect(startX+j*(cell+4.f),startY,cell,26.f),labels[k],true))
                        m.SetPref(m.dashboardTrends,L"CoveDashboardTrends",NextVisible(m.dashboardTrends,j,m.dashboardDetails));
                    p.ui.Name(std::wstring(L"Change system chart ")+std::to_wstring(j+1)+L": "+labels[k]);
                }
                if(chip(124,Rect(startX+count*(cell+4.f),startY,cell,26.f),count==4?L"4 slots":L"3 slots",false))
                    m.SetPref(m.dashboardDetails,L"CoveDashboardDetails",m.dashboardDetails^ThreeCharts);
                p.ui.Name(L"Change number of charts",std::to_wstring(count));
                continue;
            }
            const int group=((1<<choice.count)-1)<<choice.first;
            for(int j=0;j<choice.count;++j){
                const int k=choice.first+j,bit=1<<k;
                if(chip(20+k,Rect(startX+j*(cw+4.f),startY,cw,26.f),detailNames[k],(m.dashboardDetails&bit)!=0)){
                    int next=m.dashboardDetails^bit;if(next&group)m.SetPref(m.dashboardDetails,L"CoveDashboardDetails",next);
                }
            }
        }
        p.ui.Block(priorBlock);
        c.PopClip();sheet::Fades(p.ui,t,"dash.edit.scroll",view,off,content);
        const float by=a.bottom-30,buttonW=(std::min)(128.f,(Width(a)-8.f)/2);
        if(chip(40,Rect(a.left+buttonW+8,by,buttonW,27),L"Screen Time",usageView.enabled)){
            m.dashboardTime=true;m.dashboardEdit=false;p.ui.Wake();return;
        }
        if(chip(1,Rect(a.left,by,buttonW,27),L"Reset layout")){
            m.SetPref(m.dashboardMask,L"CoveDashboardSections",7);
            m.SetPref(m.dashboardDetails,L"CoveDashboardDetails",127);
            m.SetPref(m.dashboardExtras,L"CoveDashboardExtras",0);
            m.SetPref(m.dashboardTrends,L"CoveDashboardTrends",cove::trends::Default);
            m.dashboardInsights=false;
        }
        return;
    }
    constexpr float gap=10;
    const bool slim=Width(a)<580;
    auto card=[&](D2D1_RECT_F r){c.Fill(r,14,t.card);c.Stroke(r,14,t.hairTop.Alpha(.65f),1);};
    auto eyebrow=[&](std::wstring label,D2D1_RECT_F r){c.TextSp(label,r,Weight::Medium,10.5f,t.accentHi,1.35f);};
    const int other=m.dashboardExtras & (sys::dashboard::Spotlight | sys::dashboard::Attention);
    const float tools = (slim ? 104.f : 200.f) + (other ? 94.f : 0.f);
    const float modeWidth=m.contextualIsland?(std::min)(92.f,(std::max)(0.f,Width(a)-tools-4.f)):0.f;
    if(modeWidth>=58.f&&chip(90,Rect(a.left,a.top+2,modeWidth,27),L"My widgets")){
        m.SetPref(m.dashboardWorkspace,L"CoveDashboardWorkspace",1);
        p.wantPage=Model::kPgWidgets; // normal page transition; retain the entire outgoing frame
    }
    const float lead=modeWidth>=58.f?modeWidth+8.f:0.f;
    if(usageView.enabled && Width(a)-tools-lead>=110.f){
        if(chip(40,Rect(a.left+lead,a.top+2,std::min(185.f,Width(a)-tools-lead),27),
            usageView.paused?L"Time paused":usageView.unavailable?L"Time unavailable":L"Today ~"+durationText(usageView.today))){
            m.dashboardTime=true;m.dashboardInsights=false;p.ui.Wake();return;
        }
        p.ui.Name(L"Screen Time today, estimated "+durationText(usageView.today));
    } else if (Width(a)-tools-lead >= 110.f)
        c.Text(L"Overview",Rect(a.left+lead+4,a.top,Width(a)-tools-lead-4,30),Weight::Semi,21,t.text);
    if(chip(0,Rect(a.right-100,a.top+2,100,27),L"Customize")){
        m.dashboardEdit=true;m.dashboardInsights=false;p.ui.Wake();return;
    }
    if(!slim&&chip(4,Rect(a.right-195,a.top+2,88,27),L"Edit island"))m.deskEditAsk=true;
    if(other && chip(30,Rect(a.right-tools+2,a.top+2,88,27),m.dashboardInsights?L"Overview":L"Insights",m.dashboardInsights)){
        m.dashboardInsights=!m.dashboardInsights;p.ui.Wake();
    }
    if (other && m.dashboardInsights) {
        const float sectionTop=a.top+40;
        // An in-place disclosure keeps every hit target inside the compact drawer.
        const bool both = other == (sys::dashboard::Spotlight | sys::dashboard::Attention);
        const bool across = both && Width(a) >= 510;
        const float width = across ? (Width(a)-gap)*.5f : Width(a);
        const auto box = Rect(a.left, sectionTop, width, 100);
        const auto attention = !both ? box : across ? Rect(box.right+gap,box.top,width,100)
                                                   : Rect(box.left,box.bottom+gap,width,100);
        if (attention.bottom > a.bottom || width < 240) {
            c.Text(L"More space needed for insights",Rect(a.left,a.top+40,Width(a),20),Weight::Regular,12,t.textDim);
            return;
        }
        if (m.dashboardExtras & sys::dashboard::Spotlight) {
            p.dashboardVisible |= sys::dashboard::Spotlight;
            const auto& sample = m.dashboardLeaders;
            const bool fresh = sample.Fresh(GetTickCount64());
            const auto hit = p.ui.Button(Ui::Id("dash.spotlight"),box);
            card(box);
            if (hit.hover) c.Fill(box,14,t.accent.Alpha(.08f));
            eyebrow(L"RESOURCE SPOTLIGHT",Rect(box.left+13,box.top+7,Width(box)-26,18));
            std::wstring accessible = L"Open System";
            auto row = [&](float y, const wchar_t* metric, const std::wstring& name, const std::wstring& amount) {
                accessible += L", " + std::wstring(metric) + L" " + name + L" " + amount;
                c.Text(metric, Rect(box.left+13,y,40,24),Weight::Medium,11,t.textDim);
                c.Text(name, Rect(box.left+56,y,Width(box)-156,24),Weight::Medium,13,t.text);
                c.Text(amount, Rect(box.right-98,y,85,24),Weight::Semi,12,t.accentHi,Align::Right);
            };
            const std::wstring missing = sample.at ? L"Unavailable" : L"Measuring…";
            const bool cpu = fresh && sample.baseline && !sample.cpuName.empty();
            const bool ram = fresh && !sample.ramName.empty();
            row(box.top+30,L"CPU",cpu ? sample.cpuName : !fresh ? missing : !sample.baseline ? L"Measuring…" : L"No activity",
                cpu ? (sample.cpu < .005 ? L"<1%" : w::Pct(static_cast<float>(sample.cpu))) : L"");
            row(box.top+61,L"RAM",ram ? sample.ramName : fresh ? L"No reading" : missing,
                ram ? (sample.bytes < 1048576 ? L"<1 MiB" : std::to_wstring(sample.bytes / 1048576) + L" MiB") : L"");
            p.ui.Name(accessible);
            if (hit.clicked) p.wantPage = Model::kPgSystem;
        }
        if (m.dashboardExtras & sys::dashboard::Attention) {
            using namespace cove::attention;
            p.dashboardVisible |= sys::dashboard::Attention;
            card(attention);
            const auto& summary = m.dashboardAttention;
            const auto at = GetTickCount64();
            const Reading readings[] = {Read(summary.memory,at,MemoryTiming),
                Read(summary.storage,at,StorageTiming),Read(summary.battery,at,BatteryTiming)};
            const wchar_t* const labels[] = {L"High memory use", L"Low system storage", L"Low battery"};
            const wchar_t* const actions[] = {L"Open System", L"Open Windows storage settings", L"Open Windows power settings"};
            int count = 0;
            bool missing = false, checking = false;
            for (int i=0; i < (m.portable ? 3 : 2); ++i) {
                if (readings[i] == Reading::Missing) missing = true;
                if (readings[i] == Reading::Checking) checking = true;
                if (readings[i] != Reading::Warning) continue;
                if (++count > 2) continue;
                const auto bounds = Rect(attention.left+8,attention.top+29+(count-1)*32.f,width-16,29);
                const auto hit = p.ui.Button(Ui::Id("dash.attention",i),bounds);
                p.ui.Name(std::wstring(labels[i])+L", "+actions[i]);
                c.Fill(bounds,8,hit.hover ? t.track : t.cardHi);
                c.Text(labels[i],Rect(bounds.left+7,bounds.top,width-57,29),Weight::Medium,12,t.text);
                c.Text(i ? L"↗" : L"›",Rect(bounds.right-29,bounds.top,22,29),Weight::Medium,15,t.accentHi,Align::Right);
                if (hit.clicked) {
                    if (!i) p.wantPage = Model::kPgSystem;
                    else p.wantSettingsUri=i == 1 ? L"ms-settings:storagesense" : L"ms-settings:powersleep";
                }
            }
            eyebrow(count>2 ? L"ATTENTION  +1" : L"ATTENTION",Rect(attention.left+13,attention.top+7,width-26,18));
            if (count < 2) {
                if (!count) c.Text(missing ? L"Some readings unavailable" : checking ? L"Checking for issues…" : L"Nothing needs attention",
                    Rect(attention.left+13,attention.top+31,width-26,24),Weight::Medium,13,t.text);
                const auto* detail = checking ? L"Checking sustained memory use" : missing ? L"Not all device readings are available" :
                    m.portable ? L"Memory, storage and battery checked" : L"Memory and storage checked";
                c.Text(detail,Rect(attention.left+13,attention.top+63,width-26,22),Weight::Regular,11,t.textDim);
            }
        }
        return;
    }
    const bool showSystem=(m.dashboardMask&1)!=0,showWork=(m.dashboardMask&2)!=0,showDevice=(m.dashboardMask&4)!=0;

    const bool showSession=(m.dashboardDetails&8)!=0,showTasks=(m.dashboardDetails&16)!=0;
    const bool showPower=(m.dashboardDetails&32)!=0,showDisk=(m.dashboardDetails&64)!=0;
    float top=a.top+34;
    float contentH=std::max(0.f,a.bottom-top-(showDevice?62.f:0.f));
    float avail=std::min(contentH,slim&&showSystem&&showWork?430.f:showSystem&&showWork?204.f:showWork&&Width(a)>=430?112.f:showSystem?220.f:200.f);
    float leftW=slim||!showWork?Width(a):(Width(a)-gap)*.53f;
    float sysH=slim&&showWork?std::min(192.f,std::max(144.f,avail*.44f)):avail;
    auto system=Rect(a.left,top,leftW,sysH);
    auto work=!showSystem?Rect(a.left,top,Width(a),avail):slim?Rect(a.left,system.bottom+gap,Width(a),avail-sysH-gap):Rect(system.right+gap,top,Width(a)-leftW-gap,avail);
    if(showSystem){
    card(system);
    eyebrow(L"SYSTEM TRENDS",Rect(system.left+13,system.top+9,Width(system)-26,18));
    // One card, four chart slots. Only visible overview charts request GPU/disk
    // sampling; the original Insights page remains for unrelated insights.
    p.dashboardVisible |= sys::dashboard::Trends;
    using namespace cove::trends;
    const float innerW=(Width(system)-32.f)/2.f;
    const float innerH=(Height(system)-40.f)/2.f;
    const wchar_t* const labels[]={L"CPU",L"MEMORY",L"GPU",L"DISK",L"NETWORK"};
    const int icons[]={glyph::Cpu,glyph::Ram,glyph::Gpu,glyph::Disk,glyph::Network};
    const Hist* histories[]={&m.cpuHist,&m.ramHist,&m.gpuTrend,&m.diskTrend,&m.downHist};
    const int count=VisibleCount(m.dashboardDetails);
    for(int i=0;i<count;++i){
        const int k=Slot(m.dashboardTrends,i);
        const auto box=Rect(system.left+12.f+(i%2)*(innerW+8.f),system.top+32.f+(i/2)*(innerH+4.f),(count==3&&i==2)?innerW*2.f+8.f:innerW,innerH);
        if(Width(box)<55.f||Height(box)<30.f)continue;
        const Hist& h=*histories[k];
        const bool valid=h.Version()!=0&&(k!=Gpu||m.PerformanceGpuValid())&&(k!=Disk||m.DashboardDrive().valid);
        const auto id=k==Network?Ui::Id("dash.network"):Ui::Id("dash.metric",i);
        const auto hit=p.ui.Button(id,box);
        p.ui.Name(std::wstring(labels[k])+L" — open default performance manager");
        if(hit.hover)c.Fill(box,w::ControlRadius(Height(box)),t.accent.Alpha(.08f));
        c.Icon(icons[k],{box.left+9,box.top+9},14,t.textDim);
        c.Text(labels[k],Rect(box.left+21,box.top,Width(box)-22,18),Weight::Medium,10.5f,t.textDim);
        const auto value=valid?(k==Network?fmt::Rate(h.Last()):w::Pct(h.Last())):L"—";
        c.Text(value,Rect(box.left+3,box.top+16,Width(box)-6,26),Weight::Semi,k==Network?15.f:20.f,t.text);
        if(valid&&Height(box)>=48.f){
            const float scale=k==Network?(std::max)(h.Max(),65536.f):1.f;
            w::Spark(c,Rect(box.left+3,box.top+42,Width(box)-6,Height(box)-45),h.Values(),h.Version(),scale,t.accentHi,false);
        }
        if(hit.clicked){p.wantClose=true;m.performanceAction=1;}
    }
    }
    if(showWork){
    card(work);
    const bool horizontal=showSession&&showTasks&&!showSystem&&Width(work)>=430;
    float wx=work.left+13, ww=horizontal?(Width(work)-40)*.5f:Width(work)-26;
    eyebrow(L"SESSION INSIGHT",Rect(wx,work.top+9,ww,18));
    if(showSession){
    int act=m.Activity();if(act==Model::kActNone&&m.swAccum)act=Model::kActWatch;
    bool has=act!=Model::kActNone;
    bool paused=act==Model::kActTimer?m.timerPaused:act==Model::kActFocus?m.focusPaused:act==Model::kActWatch?!m.swOn:false;
    std::wstring name=act==Model::kActTimer?L"Timer":act==Model::kActFocus?(m.focusBreak?L"Break":L"Focus"):act==Model::kActWatch?L"Stopwatch":L"Start a focus session";
    if(paused)name+=L" · paused";
    std::wstring value=act==Model::kActTimer?fmt::Clock(std::ceil(m.TimerLeft())):act==Model::kActFocus?fmt::Clock(std::ceil(m.FocusLeft())):act==Model::kActWatch?fmt::Clock(static_cast<double>(m.SwMs())/1000.0):std::to_wstring(m.nowFocusMins)+L" min";
    c.Text(value,Rect(wx,work.top+25,ww,32),Weight::Semi,24,t.text);
    c.Text(name,Rect(wx,work.top+56,ww,18),Weight::Medium,12,t.textDim);
    float by=work.top+78;
    if(chip(3,Rect(wx,by,std::min(126.f,ww),26),has?L"Open session":L"Open focus",true)){
        m.toolTab=act==Model::kActTimer?Model::kTabTimer:act==Model::kActWatch?Model::kTabWatch:Model::kTabFocus;
        p.wantPage=Model::kPgTools;
    }
    }
    int completed=(int)std::count_if(m.todos.begin(),m.todos.end(),[](const auto& todo){return todo.done;});
    int total=(int)m.todos.size();
    float ty=work.top+(showSession?113.f:32.f);
    if(horizontal){
        float divider=work.left+Width(work)*.5f;
        c.Line({divider,work.top+14},{divider,work.bottom-14},t.line,1,false);
        wx=divider+13;ww=work.right-wx-13;ty=work.top+9;
    }
    if(showTasks&&work.bottom-ty>=65){
        if(!horizontal)c.Line({wx,ty},{wx+ww,ty},t.line,1,false);
        c.TextSp(L"TASKS",Rect(wx,ty+8,ww/2,17),Weight::Medium,10,t.textDim,1.2f);
        c.Text(std::to_wstring(completed)+L" / "+std::to_wstring(total),Rect(wx+ww/2,ty+8,ww/2,17),Weight::Medium,11,t.textDim,Align::Right);
        auto line=Rect(wx,ty+28,ww,4);c.Fill(line,2,t.track);
        if(total&&completed){line.right=line.left+ww*(float)completed/(float)total;c.Fill(line,2,t.accent);}
        auto next=std::find_if(m.todos.begin(),m.todos.end(),[](const auto& todo){return !todo.done;});
        if(next!=m.todos.end()&&work.bottom-ty>=66){
            auto row=Rect(wx,ty+35,ww,27);
            auto h=p.ui.Button(Ui::Id("dash.task"),row);p.ui.Name(L"Open Today: "+next->text);
            if(h.hover)c.Fill(row,w::ControlRadius(Height(row)),t.track);
            c.Icon(glyph::Box,{row.left+10,(row.top+row.bottom)/2},16,t.textDim);
            c.Text(next->text,Rect(row.left+23,row.top,Width(row)-27,Height(row)),Weight::Medium,12,t.text);
            if(h.clicked)p.wantPage=Model::kPgToday;
        }else if(work.bottom-ty>=66)c.Text(total?L"All caught up":L"Add a task in Today",Rect(wx,ty+35,ww,27),Weight::Regular,12,t.textDim);
    }
    }
    if(showDevice){
        const auto now=GetTickCount64();
        float dy=(showSystem||showWork)?top+avail+gap:top;
        auto device=Rect(a.left,dy,Width(a),std::max(0.f,std::min(56.f,a.bottom-dy)));
        if(Height(device)>=46){
            card(device);
            float left=device.left+12,col=(Width(device)-30)/(showPower&&showDisk?2:1);
            std::wstring power=m.portable&&m.batPct>=0?std::to_wstring(m.batPct)+L"%"+(m.charging?L" · Charging":L" · On battery"):L"Device uptime "+std::to_wstring(now/3600000)+L"h";
            static const wchar_t* modes[]={L"Efficiency",L"Balanced",L"Performance"};
            std::wstring detail=m.pwrMode>=0&&m.pwrMode<3?modes[m.pwrMode]:L"Power status";
            if(m.portable&&!m.charging&&m.batterySecs>0)detail=std::to_wstring(m.batterySecs/3600)+L"h "+std::to_wstring(m.batterySecs/60%60)+L"m remaining";
            if(showPower){
            c.Icon(m.charging?glyph::BatteryCharging:glyph::Battery,{left+8,device.top+16},15,t.textDim);
            c.Text(power,Rect(left+21,device.top+4,col-21,23),Weight::Medium,12,t.text);
            c.Text(detail,Rect(left+21,device.top+27,col-21,20),Weight::Regular,10.5f,t.textDim);
            }
            if(showDisk){
            float x=showPower?device.left+Width(device)/2+8:device.left+12;
            if(showPower)c.Line({x-7,device.top+8},{x-7,device.bottom-8},t.line,1,false);
            c.Icon(glyph::Pc,{x+8,device.top+16},15,t.textDim);
            const auto& drive = m.DashboardDrive();
            c.Text(drive.valid?std::to_wstring(drive.available/(1024ull*1024*1024))+L" GiB free":L"Storage unavailable",Rect(x+21,device.top+4,device.right-x-29,23),Weight::Medium,12,t.text);
            c.Text(L"System drive",Rect(x+21,device.top+27,device.right-x-29,20),Weight::Regular,10.5f,t.textDim);
            }
        }
    }
    // Floating actions belong beside their source controls in Now, not this insight page.
}

void DrawHomeStudio(PageCtx& p) {
    Canvas& c = p.ui.C();
    const Theme& t = p.shell;
    Model& m = p.m;
    const D2D1_RECT_F& a = p.area;
    const Input& in = p.ui.In();
    History::Snap snap;
    for (const Model::HomeCard& h : m.home) snap.push_back((float)(h.id + 1)); // one up: an empty spot is 0
    if (m.studioRun != pickedRun) picked = -1, pickedRun = m.studioRun; // a fresh editor starts with nothing picked
    homeHist.Sync(m.studioRun, snap, !in.down && held < 0); // a drag counts once it lands
    std::vector<int> here = {Model::kHmWeather, Model::kHmWifi, Model::kHmBt, Model::kHmPower, Model::kHmMic, Model::kHmCpu, Model::kHmMem, Model::kHmDown,
                             Model::kHmLock, Model::kHmSleep, Model::kHmSignOut, Model::kHmRestart, Model::kHmShutdown};
    for (int i = 0; i < Model::kToolTiles; ++i)
        if (m.TileHere(i)) here.push_back(i);
    float panelW = (std::min)(kPickerMaxW, Width(a) - 2 * sheet::kStudioEdge), inner = panelW - 2 * kPickerPad;
    int cols = (std::max)(2, (int)((inner + sheet::kPickGap) / (kPickMinW + sheet::kPickGap))), rows = ((int)here.size() + cols - 1) / cols;
    float wantW = m.homeAreaW > 0 ? m.homeAreaW : kBoardW, wantH = m.homeAreaH > 0 ? m.homeAreaH : kBoardH;
    float room = Height(a) - 2 * sheet::kStudioEdge - sheet::kPanelGap, chrome = 2 * kPickerPad + kPickerHeadH + kPickerPad / 2;
    float boardW = (std::min)(wantW + 2 * sheet::kBoardPad, Width(a) - 2 * sheet::kStudioEdge);
    float boardH = (std::min)(wantH + 2 * sheet::kBoardPad, room - chrome - kPickViewMin); // the board as the page has it; the gallery gives way and scrolls
    float panelH = (std::min)(chrome + rows * sheet::kPickH + (rows - 1) * sheet::kPickGap, room - boardH);
    float mid = (a.left + a.right) / 2, top = a.top + (Height(a) - boardH - sheet::kPanelGap - panelH) / 2; // the two together, in the middle of the screen
    D2D1_RECT_F board = Rect(mid - boardW / 2, top, boardW, boardH), panel = Rect(mid - panelW / 2, board.bottom + sheet::kPanelGap, panelW, panelH);
    sheet::Surface(c, t, board, t.bg.Alpha(sheet::kBoardFill));
    HomeBoard(p, Inset(board, sheet::kBoardPad, sheet::kBoardPad));
    sheet::Surface(c, t, panel, t.cardHi);
    HomePicker(p, panel, here, cols);
    bool onSheet = Inside(board, in.pressPos) || Inside(panel, in.pressPos);
    if (held < 0 && in.released && !onSheet) p.wantClose = true; // a click away, as in the long pill's editor
    if (in.rclick && !Inside(board, in.mouse) && !Inside(panel, in.mouse)) p.wantClose = true;
}

void CovePlayer(PageCtx& p,const D2D1_RECT_F& r){Player(p,r);}
