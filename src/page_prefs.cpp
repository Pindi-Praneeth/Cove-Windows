// The settings that came after the first instruments: smaller cards of switches, chips and sliders, two across, under the others.
#include <algorithm>
#include <cmath>
#include <cwchar>

#include "anim.h"
#include "glyphs.h"
#include "page_sheet.h"
#include "preview.h"
#include "starfall.h"
#include "entry.h"
#include "report.h"
#include "rim.h"
#include "stageprefs.h"
#include "tray.h"
#include "version.h"
#include "weather_credit.h"

using namespace sheet;

namespace {

constexpr float kRowH = 30; // one switch or slider line inside a card
constexpr float kKnobH = 22;
constexpr float kChipH = 28;
constexpr float kNoteH = 17; // one line of a two-line label
constexpr int kBatLowMin = 5, kBatLowMax = 50; // the low battery pill, in percent
constexpr int kScaleMin = 80, kScaleMax = 130; // ui scale, percent
constexpr float kHoldSec = 1.2f; // hold to reset everything
constexpr float kOffAlpha = 0.4f; // a control that does nothing right now, greyed

bool SwitchRow(Ui& ui, const Theme& t, const char* id, const D2D1_RECT_F& r, const wchar_t* label, bool on, bool live, bool enabled = true) { // label left, switch right; true when flipped
    Canvas& c = ui.C();
    float cy = (r.top + r.bottom) / 2;
    Ui::Hit h = live && enabled ? ui.Button(Ui::Id(id, 1), {r.left, r.top, r.right - 52, r.bottom}) : Ui::Hit{}; // the words flip it too
    if (live && enabled) ui.NoStop(); // one control, one stop: the switch's
    c.Text(label, {r.left, r.top, r.right - 56, r.bottom}, Weight::Regular, 11.5f, enabled ? t.text : t.textLow);
    bool flip = w::Switch(ui, t, Ui::Id(id), {r.right - 24, cy}, on, live && enabled);
    if (live && enabled) ui.Name(label);
    return flip || h.clicked;
}

void Note(Canvas& c, const Theme& t, const D2D1_RECT_F& in, float y, const std::wstring& text) { // a quiet line under the controls
    c.Text(text, Rect(in.left, y, Width(in), 16), Weight::Light, 10.5f, t.textDim);
}

void Flip(Model& m, int& field, const wchar_t* key) { m.SetPref(field, key, field ? 0 : 1); }

void Power(PageCtx& p, const D2D1_RECT_F& r, bool live) { // battery pills: plugged in, unplugged, running low
    Ui& ui = p.ui;
    Canvas& c = ui.C();
    const Theme& t = p.shell;
    Model& m = p.m;
    D2D1_RECT_F in = Box(c, t, r, L"Power");
    if (SwitchRow(ui, t, "set.pwr.pills", Rect(in.left, in.top, Width(in), kRowH), L"Charging and on battery pills", m.powerPills != 0, live))
        Flip(m, m.powerPills, L"PowerPills");
    float v = (m.batLow - kBatLowMin) / (float)(kBatLowMax - kBatLowMin);
    bool done = false;
    if (Knob(ui, t, Ui::Id("set.pwr.low"), Rect(in.left, in.top + kRowH + 6, Width(in), kSlideH), L"Low at", std::to_wstring(m.batLow) + L"%", v, live, done,
             1.0f / (kBatLowMax - kBatLowMin)))
        m.batLow = kBatLowMin + (int)std::lround(v * (kBatLowMax - kBatLowMin));
    if (done) m.SetPref(m.batLow, L"BatteryLow", m.batLow);
    Note(c, t, in, in.top + kRowH + kSlideH + 12, L"The low pill shows even in do not disturb");
}

const wchar_t* WidgetName(int w) {
    static const wchar_t* const kNames[Model::kWidgets] = {L"Nothing", L"Weather", L"Battery", L"CPU", L"RAM", L"Network", L"Workspace", L"Language", L"Window", L"Disk", L"GPU", L"Markets"};
    return kNames[(w >= 0 && w < Model::kWidgets) ? w : 0];
}

void Pill(PageCtx& p, const D2D1_RECT_F& r, bool live) { // the resting pill: always up, which two widgets flank its clock, the activity bubble
    Ui& ui = p.ui;
    Canvas& c = ui.C();
    const Theme& t = p.shell;
    Model& m = p.m;
    D2D1_RECT_F in = Box(c, t, r, L"Status pill");
    if (SwitchRow(ui, t, "set.pill.always", Rect(in.left, in.top, Width(in), kRowH), L"Always show the pill", m.pillAlways != 0, live)) Flip(m, m.pillAlways, L"PillAlways");
    float cw = (Width(in) - 8) / 2, y = in.top + kRowH + 2;
    int* sides[2] = {&m.pillLeft, &m.pillRight};
    const wchar_t* keys[2] = {L"PillLeft", L"PillRight"};
    for (int i = 0; i < 2; ++i) { // tap to step through the widgets
        int& wv = *sides[i];
        bool noWork = wv == Model::kWWork && m.tiler == sys::Tiler::kNone; // saved from when a tiling manager was here: it says nothing now
        std::wstring label = std::wstring(i ? L"Right: " : L"Left: ") + WidgetName(noWork ? Model::kWNone : wv);
        if (w::Chip(ui, t, Ui::Id("set.pill.w", i), Rect(in.left + i * (cw + 8), y, cw, kChipH), label, wv != Model::kWNone && !noWork) && live) {
            int next = (wv + 1) % Model::kWidgets;
            if (next == Model::kWBattery && !m.portable) next = (next + 1) % Model::kWidgets; // no battery to show
            if (next == Model::kWWork && m.tiler == sys::Tiler::kNone) next = (next + 1) % Model::kWidgets; // no workspaces without a tiling manager
            m.SetPref(wv, keys[i], next);
        }
    }
    if (SwitchRow(ui, t, "set.pill.bubble", Rect(in.left, y + kChipH + 4, Width(in), kRowH), L"Show running activities on island", m.activityBubble != 0, live))
        Flip(m, m.activityBubble, L"ActivityBubble");
}

void DeskCard(PageCtx& p, const D2D1_RECT_F& r, bool live) { // the long pill on the desktop: on or off, and into its editor
    Ui& ui = p.ui;
    Canvas& c = ui.C();
    const Theme& t = p.shell;
    Model& m = p.m;
    D2D1_RECT_F in = Box(c, t, r, L"Island layout");
    if (m.contextualIsland) {
        if (Act(ui, t, Ui::Id("set.desk.edit"), Rect(in.left, in.top, 120, 30), L"Customize", true, false, live)) m.deskEditAsk = true;
        if (Width(in)>=390) Note(c,t,Rect(in.left+130,in.top,Width(in)-130,30),in.top+7,L"Widgets, shape, material and pinning");
        return;
    }
    constexpr float kSegW = 124, kSegH = 26; // narrow: the card's half the sheet, and the labels need their room
    static const wchar_t* const kForms[] = {L"Auto", L"Custom"};
    bool desk = m.pillDesk != 0; // the long pill is the desktop pill's other form: with no pill on the desktop, that row has nothing to pick
    auto row = [&](const char* id, float y, const wchar_t* label, int& field, const wchar_t* key, bool can) { // which pill a place wears
        c.Text(label, Rect(in.left, y, Width(in) - kSegW - 8, kRowH), Weight::Regular, 12.5f, can ? t.text : t.textLow);
        int v = Segmented(ui, t, id, Rect(in.right - kSegW, y + (kRowH - kSegH) / 2, kSegW, kSegH), kForms, 2, can && field ? 1 : 0, live && can);
        if (v >= 0 && v != (field ? 1 : 0)) m.SetPref(field, key, v);
    };
    row("set.desk.form", in.top, L"On the desktop", m.deskPill, L"DeskPill", desk);
    row("set.apps.form", in.top + kRowH + 2, L"Not on desktop", m.deskApps, L"DeskApps", true);
    constexpr float kBtnW = 120, kBtnH = 30, kBtnGap = 10, kWordsDrop = 7;
    float by = in.top + 2 * kRowH + 8;
    if (Act(ui, t, Ui::Id("set.desk.edit"), Rect(in.left, by, kBtnW, kBtnH), L"Customize", true, false, live)) m.deskEditAsk = true;
    std::wstring note = !desk ? L"Desktop pill is off" : m.deskEveryScreen && m.screenList.size() > 1 ? L"Pill on every screen" : L"Or right click the pill";
    Note(c, t, Rect(in.left + kBtnW + kBtnGap, in.top, Width(in) - kBtnW - kBtnGap, Height(in)), by + kWordsDrop, note);
}

void PanelOpts(PageCtx& p, const D2D1_RECT_F& r, bool live) { // how the panel behaves, in either layout: pinned open, floating clear of the edge
    Ui& ui = p.ui;
    Canvas& c = ui.C();
    const Theme& t = p.shell;
    Model& m = p.m;
    D2D1_RECT_F in = Box(c, t, r, L"Panel");
    constexpr float kOptH = 25, kOptGap = 2, kNoteTop = 8, kNoteGap = 15; // three switches and two notes in the card: rows a bit shorter than kRowH to fit
    if (SwitchRow(ui, t, "set.pinned", Rect(in.left, in.top, Width(in), kOptH), L"Pinned open", m.pinned != 0, live)) Flip(m, m.pinned, L"Pinned");
    if (SwitchRow(ui, t, "set.pill.reserve", Rect(in.left, in.top + kOptH + kOptGap, Width(in), kOptH), L"Reserve space for the pill", m.pillReserve != 0, live)) Flip(m, m.pillReserve, L"PillReserve");
    if (SwitchRow(ui, t, "set.floating", Rect(in.left, in.top + 2 * (kOptH + kOptGap), Width(in), kOptH), L"Floating card", m.floating != 0, live)) Flip(m, m.floating, L"Floating");
    float notes = in.top + 3 * kOptH + kNoteTop;
    Note(c, t, in, notes, L"Pinned or reserved: maximized windows end below it");
    Note(c, t, in, notes + kNoteGap, L"Floating: a card with a gap from the edge");
}

void Dashboard(PageCtx& p, const D2D1_RECT_F& r, bool live) { // a screen of tiles that stays open behind your windows
    Ui& ui = p.ui;
    Canvas& c = ui.C();
    const Theme& t = p.shell;
    Model& m = p.m;
    D2D1_RECT_F in = Box(c, t, r, L"Fullscreen dashboard");
    if (m.screenList.empty()) m.screenList = sys::ListScreens();
    const auto& list = m.screenList;
    RECT box = list.empty() ? RECT{0, 0, 16, 9} : list[0].rc; // your screens as they're arranged, to scale
    for (const auto& s : list) {
        box.left = (std::min)(box.left, s.rc.left), box.top = (std::min)(box.top, s.rc.top);
        box.right = (std::max)(box.right, s.rc.right), box.bottom = (std::max)(box.bottom, s.rc.bottom);
    }
    D2D1_RECT_F map = {in.left + 4, in.top + 2, in.right - 4, in.bottom - 38};
    float bw = (float)(box.right - box.left), bh = (float)(box.bottom - box.top), k = (std::min)(Width(map) / bw, Height(map) / bh);
    float ox = (map.left + map.right - bw * k) / 2, oy = (map.top + map.bottom - bh * k) / 2;
    int on = 0;
    for (int i = 0; i < (int)list.size(); ++i) { // tap a screen: dashboard there, or the desktop again
        const auto& s = list[i];
        D2D1_RECT_F q = {ox + (s.rc.left - box.left) * k + 2, oy + (s.rc.top - box.top) * k + 2, ox + (s.rc.right - box.left) * k - 2, oy + (s.rc.bottom - box.top) * k - 2};
        uint32_t id = Ui::Id("set.board.scr", i);
        Ui::Hit h = live ? ui.Button(id, q) : Ui::Hit{};
        bool dash = m.Spot(s.id) != nullptr;
        if (live) {
            ui.Mark(Ui::Role::Toggle, dash);
            ui.Name(L"Dashboard on screen " + std::to_wstring(s.number ? s.number : i + 1));
        }
        on += dash;
        float lit = ui.Smooth(id + 10, dash ? 1.0f : 0, 14);
        c.FillV(q, 6, t.track.Alpha(0.9f).Mix(t.accent.Alpha(0.30f), lit), t.track.Alpha(0.5f).Mix(t.accent.Alpha(0.16f), lit));
        c.Stroke(q, 6, t.accent.Alpha(lit).Mix(t.text.Alpha(0.5f), h.hover ? 0.5f * (1 - lit) : 0), lit > 0.5f ? 1.5f : 1);
        if (lit > 0.01f) // a few little tiles: this one is a dashboard
            for (int y = 0; y < 2; ++y)
                for (int x = 0; x < 3; ++x) {
                    float tw = (Width(q) - 16) / 3, th = (Height(q) - 13) / 2;
                    c.Fill(Rect(q.left + 4 + x * (tw + 4), q.top + 4 + y * (th + 5), tw, th), 2, t.accentHi.Alpha(0.35f * lit));
                }
        c.Text(std::to_wstring(s.number ? s.number : i + 1), q, Weight::Medium, (std::min)(14.0f, Height(q) * 0.45f), t.text.Alpha(0.55f + 0.45f * lit), Align::Center);
        if (h.clicked) m.SetBoardOn(s.id, !dash);
    }
    Note(c, t, in, in.bottom - 34, on ? L"Ctrl+Alt+B: that screen back to the desktop and again" : L"Tap a screen to fill it with live tiles");
    Note(c, t, in, in.bottom - 16, on ? L"Right click a dashboard to arrange its tiles" : L"Each one has its own layout, any size of screen");
}

constexpr float kBoxChrome = 30 + 10; // a card's title above and margin below its inner area

// Read-only help remains a compact, searchable inline note, not a grid tile.
constexpr float kInlineInfoH = 42, kEditedInfoH = 58;
void InlineInfo(PageCtx& p, const D2D1_RECT_F& r, const wchar_t* title, const wchar_t* first, const wchar_t* second = nullptr) {
    Canvas& c = p.ui.C();
    const Theme& t = p.shell;
    if (boxesSeen) boxesSeen->push_back({title, r});
    if (glowA > 0.002f && glowTitle && !wcscmp(glowTitle, title)) {
        c.Fill(r, 7, t.accent.Alpha(0.10f * glowA));
        c.Stroke(r, 7, t.accent.Alpha(0.85f * glowA), 1.5f);
    }
    const auto in = Inset(r, 6, 3);
    c.Text(title, Rect(in.left, in.top, Width(in), 16), Weight::Semi, 11.5f, t.text);
    Note(c, t, in, in.top + 17, first);
    if (second) Note(c, t, in, in.top + 34, second);
}

void Edited(PageCtx& p, const D2D1_RECT_F& r) {
    InlineInfo(p, r, L"Pages and tiles", L"Right-click the rail to edit your pages",
               L"Right-click the Tools tiles to arrange them");
}

void Media(PageCtx& p, const D2D1_RECT_F& r, bool live) { // what the player is made of
    Ui& ui = p.ui;
    Canvas& c = ui.C();
    const Theme& t = p.shell;
    Model& m = p.m;
    D2D1_RECT_F in = Box(c, t, r, L"Media");
    struct Opt {
        const wchar_t* label;
        int* field;
        const wchar_t* key; // none: it has its own setter
    } opts[] = {{L"Compact player", &m.mediaCompact, L"MediaCompact"}, {L"Music (simple island)", &m.pillMusic, L"PillMusic"}, {L"Album art", &m.showArt, L"ShowArt"},
                {L"Art background", &m.artBack, nullptr}, {L"Visualizer", &m.vizOn, L"Visualizer"}, {L"Waveform", &m.mediaWave, L"MediaWave"},
                {L"Lyrics", &m.mediaLyrics, L"MediaLyrics"}}; // lyrics: beside the song on the media page; fullscreen's are in its own editor
    constexpr int kN = (int)std::size(opts);
    constexpr float kGap = 6, kPad = 24, kSize = 11.5f; // kPad: the chip's own inset both sides, and air
    float want[kN];
    int row[kN], rows = 1;
    float x = 0;
    for (int i = 0; i < kN; ++i) { // chips as wide as their words, wrapped: fixed columns cut the long ones off
        if(m.contextualIsland&&m.islandCustom&&opts[i].field==&m.pillMusic){want[i]=0;row[i]=rows-1;continue;}
        want[i] = c.Measure(opts[i].label, Weight::Medium, kSize) + kPad;
        if (x > 0 && x + want[i] > Width(in)) ++rows, x = 0;
        row[i] = rows - 1;
        x += want[i] + kGap;
    }
    float h = (std::min)(kChipH, (Height(in) - 2 - (rows - 1) * kGap) / rows); // three rows squeeze a little
    for (int r0 = 0, i = 0; r0 < rows; ++r0) { // each row stretched to the edge, the spare split evenly
        int first = i;
        float used = 0;
        for (; i < kN && row[i] == r0; ++i) used += want[i];
        int k = i - first;
        float extra = (Width(in) - used - (k - 1) * kGap) / k;
        x = in.left;
        for (int j = first; j < i; ++j) { // lit chips: on or off at a glance
            if(want[j]==0)continue;
            float wdt = want[j] + extra;
            D2D1_RECT_F q = Rect(x, in.top + 2 + r0 * (h + kGap), wdt, h);
            x += wdt + kGap;
            bool wave = opts[j].field == &m.mediaWave; // the media page's one visualizer: lit only for the waveform, the edge glow is picked in fullscreen's editor
            bool on = wave ? m.mediaWave == rim::kMediaBars : *opts[j].field != 0;
            if (!w::Chip(ui, t, Ui::Id("set.media", j), q, opts[j].label, on) || !live) continue;
            if (wave) m.SetPref(m.mediaWave, L"MediaWave", on ? rim::kMediaGlow : rim::kMediaBars);
            else if (opts[j].key) Flip(m, *opts[j].field, opts[j].key);
            else m.SetArtBack(m.artBack == 0); // shared: halobar's player follows
        }
    }
    if (rows < 3) Note(c, t, in, in.top + 2 + rows * (h + kGap), L"Edit it from fullscreen"); // only when it has the room
}

constexpr float kTourH = 30 + 10 + kRowH + 6; // the tour card: its title and one row
constexpr float kTourBtnW = 128;

void Tour(PageCtx& p, const D2D1_RECT_F& r, bool live) { // the same optional introduction, replayable on demand
    Ui& ui = p.ui;
    Canvas& c = ui.C();
    const Theme& t = p.shell;
    Model& m = p.m;
    D2D1_RECT_F in = Box(c, t, r, L"Tour");
    if (Act(ui, t, Ui::Id("set.tour"), Rect(in.left, in.top, kTourBtnW, kRowH), L"Replay", false, false, live)) m.tourAsk = true;
    c.Text(L"Optional, no account needed",Rect(in.left+kTourBtnW+12,in.top,Width(in)-kTourBtnW-12,kRowH),Weight::Regular,11.5f,t.textDim);
}

void FullBtns(PageCtx& p, const D2D1_RECT_F& r, bool live) { // the two faint marks in the fullscreen player's corner: everything else about it is in its own editor
    Ui& ui = p.ui;
    Canvas& c = ui.C();
    const Theme& t = p.shell;
    Model& m = p.m;
    D2D1_RECT_F in = Box(c, t, r, L"Fullscreen");
    if (SwitchRow(ui, t, "set.stage.lyrbtn", Rect(in.left, in.top, Width(in), kRowH), L"Show lyrics button", m.stageLyrBtn != 0, live)) Flip(m, m.stageLyrBtn, L"StageLyricsButton");
    if (SwitchRow(ui, t, "set.stage.editbtn", Rect(in.left, in.top + kRowH, Width(in), kRowH), L"Show the edit button", m.stageEditBtn != 0, live)) Flip(m, m.stageEditBtn, L"StageEditButton");
}

constexpr float kAwayChipW = 128; // the put-away key's capture chip, as wide as a fullscreen key's

void Opening(PageCtx& p, const D2D1_RECT_F& r, bool live) { // the closed island: only the shortcut opens it, wherever it is
    Ui& ui = p.ui;
    Canvas& c = ui.C();
    const Theme& t = p.shell;
    Model& m = p.m;
    D2D1_RECT_F in = Box(c, t, r, L"Opening");
    if (SwitchRow(ui, t, "set.keyonly", Rect(in.left, in.top, Width(in), kRowH), L"Open only with the shortcut", m.keyOnly != 0, live)) Flip(m, m.keyOnly, L"KeyOnly");
    D2D1_RECT_F row = Rect(in.left, in.top + kRowH, Width(in), kRowH); // the shortcut that puts the pill away: click, then press it
    c.Text(L"Put the pill away", {row.left, row.top, row.right - kAwayChipW - 8, row.bottom}, Weight::Regular, 11.5f, t.text);
    D2D1_RECT_F chip = {row.right - kAwayChipW, row.top + 1, row.right, row.bottom - 1};
    bool waiting = m.clipKeyWhich == Model::kAwayPick;
    std::wstring shown = waiting ? L"Press a key" : (m.awayKey & 0xFF) ? StagePrefs::Name((UINT)m.awayKey) : L"None";
    if (w::Chip(ui, t, Ui::Id("set.awaykey"), chip, shown, waiting) && live) m.clipKeyWhich = waiting ? 0 : Model::kAwayPick, StagePrefs::Get().capture = 0;
    if (live) ui.Name(L"Put the pill away shortcut", shown);
    if (waiting && ui.In().pressed && !Inside(chip, ui.In().mouse)) m.clipKeyWhich = 0; // clicked away: the key stays as it was
    float y = row.bottom + 4;
    if (waiting) {
        Note(c, t, in, y, L"Ctrl or Alt with a key, or an F key");
        Note(c, t, in, y + kNoteH, L"Esc keeps it, Backspace: none");
    } else if (m.awayKeyClash) {
        c.Text(L"Another app holds that shortcut: pick another", Rect(in.left, y, Width(in), 16), Weight::Light, 10.5f, kDanger);
    } else { // the rest is mouse only: said once here, nowhere else would anyone find it
        Note(c, t, in, y, L"Hold Alt over the pill to click through it");
        Note(c, t, in, y + kNoteH, L"Middle-click or flick it sideways to move it aside");
    }
}

void OverFullscreen(PageCtx& p, const D2D1_RECT_F& r, bool live) { // the pill over games and videos: off, it goes away for them
    Ui& ui = p.ui;
    Canvas& c = ui.C();
    const Theme& t = p.shell;
    Model& m = p.m;
    D2D1_RECT_F in = Box(c, t, r, L"Fullscreen apps");
    if (SwitchRow(ui, t, "set.pill.full", Rect(in.left, in.top, Width(in), kRowH), L"Stay up in fullscreen", m.pillFull != 0, live)) Flip(m, m.pillFull, L"PillFullscreen");
    if (SwitchRow(ui, t, "set.pill.fullopen", Rect(in.left, in.top + kRowH, Width(in), kRowH), L"Click the pill to open the panel", m.pillFullOpen != 0, live && m.pillFull != 0, m.pillFull != 0)) Flip(m, m.pillFullOpen, L"PillFullOpen");
    Note(c, t, in, in.top + 2 * kRowH + 4, L"Needs Always show the pill");
    Note(c, t, in, in.top + 2 * kRowH + 4 + kNoteH, L"Not for exclusive fullscreen games");
}

void Apps(PageCtx& p, const D2D1_RECT_F& r, bool live) { // the edge over an app window: only the shortcut opens it, or how long it waits
    Ui& ui = p.ui;
    Canvas& c = ui.C();
    const Theme& t = p.shell;
    Model& m = p.m;
    D2D1_RECT_F in = Box(c, t, r, L"Over apps");
    D2D1_RECT_F row = Rect(in.left, in.top, Width(in), 2 * kNoteH);
    Ui::Hit h = live ? ui.Button(Ui::Id("set.apps.key", 1), {row.left, row.top, row.right - 52, row.bottom}) : Ui::Hit{}; // the words flip it too
    if (live) ui.NoStop();
    c.Text(L"Open with the shortcut", Rect(row.left, row.top, Width(row) - 56, kNoteH), Weight::Regular, 11.5f, t.text); // two lines: the whole name, nothing cut
    c.Text(L"only over apps", Rect(row.left, row.top + kNoteH, Width(row) - 56, kNoteH), Weight::Regular, 11.5f, t.text);
    bool appFlip = w::Switch(ui, t, Ui::Id("set.apps.key"), {row.right - 24, (row.top + row.bottom) / 2}, m.appKeyOnly != 0, live);
    if (live) ui.Name(L"Open with the shortcut only over apps");
    if ((appFlip || h.clicked) && live) Flip(m, m.appKeyOnly, L"AppKeyOnly");
    bool can = m.appKeyOnly == 0; // the shortcut alone: no hover left to wait for
    float dim = ui.Smooth(Ui::Id("set.apps.dim"), can ? 1.0f : kOffAlpha, 14);
    bool layered = dim < 0.999f;
    if (layered) c.Target()->PushLayer(D2D1::LayerParameters(D2D1::InfiniteRect(), nullptr, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE, D2D1::IdentityMatrix(), dim), nullptr);
    constexpr int hi = Model::kAppHoverMax, step = Model::kAppHoverStep;
    float v = m.appHoverMs / (float)hi;
    bool done = false;
    if (Knob(ui, t, Ui::Id("set.apps.ms"), Rect(in.left, row.bottom + 6, Width(in), kSlideH), L"Hover delay over apps", std::to_wstring(m.appHoverMs) + L" ms", v,
             live && can, done, (float)step / hi))
        m.appHoverMs = (int)std::lround(v * hi / step) * step; // 50 ms steps
    if (done) m.SetPref(m.appHoverMs, L"AppHoverMs", m.appHoverMs);
    if (layered) c.Target()->PopLayer();
}

constexpr float kKeyW = 128; // a fullscreen key's capture chip

std::wstring NowPlaying(Model& m) { // for the problem report: the player and what came of its lyrics, never the song itself
    const sys::Track& tr = m.track;
    auto yes = [](bool b) { return b ? L"yes" : L"no"; };
    std::wstring s;
    if (!m.hasTrack) return L"  Nothing playing\r\n";
    double ago = tr.stamp ? (double)(GetTickCount64() - tr.stamp) / 1000 : -1;
    s += L"  App: " + (tr.app.empty() ? std::wstring(L"(unnamed)") : tr.app) + L", music: " + yes(tr.music) + L", " + (tr.playing ? L"playing" : L"paused") + L"\r\n";
    s += L"  Length: " + (tr.duration > 0 ? fmt::Clock(tr.duration / 1e7) : std::wstring(L"not reported")) + L", position: " +
         (tr.stamp ? fmt::Clock(tr.position / 1e7) + L", reported " + std::to_wstring((long long)ago) + L" s ago" : std::wstring(L"not reported")) + L"\r\n";
    s += std::wstring(L"  Lyrics switches: media page ") + yes(m.mediaLyrics != 0) + L", fullscreen " + yes(m.fullLyrics != 0) + L"\r\n";
    std::wstring state;
    if (!tr.music) state = L"not looked up (not a music app or site)";
    else if (tr.duration <= 0) state = L"not looked up (no song length)";
    else if (auto doc = m.lyrics.Get(m.CurrentLyricKey()); !doc) state = L"not found yet (still looking, or lrclib.net out of reach)";
    else if (doc->lines.empty()) state = doc->done ? L"none found for this song" : L"looking";
    else state = std::to_wstring(doc->lines.size()) + L" lines" + (doc->lines.front().words.empty() ? L", by line" : L", word by word") + (doc->interim ? L", early copy" : L"");
    s += L"  Lyrics: " + state + L"\r\n";
    return s;
}

void Fullscreen(PageCtx& p, const D2D1_RECT_F& r, bool live) { // the keys that split the fullscreen player across two screens, and swap its halves
    Ui& ui = p.ui;
    Canvas& c = ui.C();
    const Theme& t = p.shell;
    StagePrefs& sp = StagePrefs::Get();
    D2D1_RECT_F in = Box(c, t, r, L"Fullscreen keys");
    static const wchar_t* const labels[StagePrefs::kKeys] = {L"Two screens", L"Swap screens", L"Lyrics only"};
    constexpr float kNoteRoom = 16; // the line under the keys
    float step = (std::min)(kRowH + 4, (Height(in) - kNoteRoom) / StagePrefs::kKeys), rowH = step - 4; // three to the card: rows as tall as fit
    for (int i = 0; i < StagePrefs::kKeys; ++i) { // label left, the key on the right: click it, then press the new one
        D2D1_RECT_F row = Rect(in.left, in.top + i * step, Width(in), rowH);
        bool waiting = sp.capture == i + 1;
        c.Text(labels[i], {row.left, row.top, row.right - kKeyW - 8, row.bottom}, Weight::Regular, 11.5f, t.text);
        D2D1_RECT_F chip = {row.right - kKeyW, row.top + 1, row.right, row.bottom - 1};
        if (w::Chip(ui, t, Ui::Id("set.fullkey", i), chip, waiting ? std::wstring(L"Press a key") : StagePrefs::Name(sp.KeyOf(i + 1)), waiting) && live) sp.capture = waiting ? 0 : i + 1, sp.clash = false;
    }
    float end = in.top + StagePrefs::kKeys * step;
    if (sp.capture && ui.In().pressed && !Inside({in.right - kKeyW, in.top, in.right, end}, ui.In().mouse)) sp.capture = 0; // clicked away: the key stays as it was
    Note(c, t, in, end + 2, sp.capture ? (sp.clash ? L"That key is already used in fullscreen" : L"Esc keeps the key it had") : L"While fullscreen is open");
}

void Display(PageCtx& p, const D2D1_RECT_F& r, bool live) { // how big everything is
    Ui& ui = p.ui;
    Canvas& c = ui.C();
    const Theme& t = p.shell;
    Model& m = p.m;
    D2D1_RECT_F in = Box(c, t, r, L"Display");
    static int scaleDrag = -1; // shown while dragging, applied on release: the panel resizing under the mouse would fight the drag
    if (!ui.IsActive(Ui::Id("set.scale"))) scaleDrag = -1; // let go anywhere, or the panel closed: back to what's saved
    float sv = ((scaleDrag >= 0 ? scaleDrag : m.uiScale) - kScaleMin) / (float)(kScaleMax - kScaleMin);
    bool sdone = false;
    if (Knob(ui, t, Ui::Id("set.scale"), Rect(in.left, in.top + 2, Width(in), kSlideH), L"Size",
             std::to_wstring(scaleDrag >= 0 ? scaleDrag : m.uiScale) + L"%", sv, live, sdone, 5.0f / (kScaleMax - kScaleMin)))
        scaleDrag = kScaleMin + (int)std::lround(sv * (kScaleMax - kScaleMin) / 5) * 5; // 5% steps
    if (sdone && scaleDrag >= 0) {
        m.SetPref(m.uiScale, L"UiScale", scaleDrag);
        scaleDrag = -1;
    }
    Note(c, t, in, in.top + kSlideH + 8, L"The panel, the pill and their text");
    Note(c, t, in, in.top + kSlideH + 26, L"Applied when you let go of the slider");
}

void Weather(PageCtx& p, const D2D1_RECT_F& r, bool live) { // a city typed in, instead of finding you by your ip address
    Ui& ui = p.ui;
    Canvas& c = ui.C();
    const Theme& t = p.shell;
    Model& m = p.m;
    D2D1_RECT_F in = Box(c, t, r, L"Weather");
    constexpr float kUnitW = 40, kUnitGap = 4, kUnitSpace = 2 * kUnitW + kUnitGap + 10; // °C and °F, right of the city
    static const wchar_t* const kUnits[] = {L"°C", L"°F"};
    for (int i = 0; i < 2; ++i) {
        D2D1_RECT_F q = Rect(in.right - (2 - i) * kUnitW - (1 - i) * kUnitGap, in.top + 3, kUnitW, kChipH);
        if (w::Chip(ui, t, Ui::Id("set.wx.unit", i), q, kUnits[i], m.fahr == i) && live && m.fahr != i) m.SetPref(m.fahr, L"Fahrenheit", i);
    }
    D2D1_RECT_F whole = in; // the notes under it still run the card's width
    in.right -= kUnitSpace; // the city has the rest of the row
    std::wstring city = m.weather.City();
    D2D1_RECT_F field = Rect(in.left, in.top + 2, Width(in) - (city.empty() || m.cityFocus ? 0 : 36), 30);
    uint32_t id = Ui::Id("set.city");
    Ui::Hit h = live ? ui.Button(id, field) : Ui::Hit{};
    c.Fill(field, 15, t.track.Alpha(0.7f));
    c.Stroke(field, 15, m.cityFocus ? t.accent : h.hover ? t.text.Alpha(0.4f) : t.hairTop, m.cityFocus ? 1.5f : 1);
    c.Icon(glyph::Place, {field.left + 16, (field.top + field.bottom) / 2}, 16, m.cityFocus ? t.accentHi : t.textDim);
    D2D1_RECT_F text = {field.left + 30, field.top, field.right - 10, field.bottom};
    if (m.cityFocus) {
        float wdt = c.TextOnce(m.cityEdit, text, Weight::Regular, 12, t.text);
        if (std::fmod(ui.Now(), 1.0) < 0.55) c.Line({text.left + wdt + 1.5f, field.top + 8}, {text.left + wdt + 1.5f, field.bottom - 8}, t.text, 1.5f); // caret
        if (m.cityEdit.empty()) c.Text(L"Type a city, enter to search", {text.left + 6, text.top, text.right, text.bottom}, Weight::Light, 12, t.textDim);
        ui.KeepAlive();
        if (ui.In().pressed && !Inside(field, ui.In().mouse)) m.CommitCity(); // clicked away: search what's there
    } else {
        c.Text(city.empty() ? (m.cfg.weather?L"Automatic, from your connection":L"Type a city to enable") : city, text, Weight::Regular, 12, city.empty() ? t.textDim : t.text);
    }
    if (h.clicked && !m.cityFocus) {
        m.cityFocus = true;
        m.cityEdit = city;
    }
    if (!city.empty() && !m.cityFocus &&
        w::IconBtn(ui, t, Ui::Id("set.city.x"), {in.right - 15, field.top + 15}, 28, glyph::Close, 16, live)) { // back to automatic
        m.cityEdit.clear();
        m.CommitCity();
    }
    int st = m.weather.State();
    const wchar_t* note = st == sys::WxSvc::kCitySearching ? L"Looking it up…"
                        : st == sys::WxSvc::kCityMissing ? L"No place by that name, try another spelling"
                        : city.empty() ? (m.cfg.weather?L"IP-API location lookup uses unencrypted HTTP":L"Weather is off until you enter a city")
                                       : L"City and forecast requested via HTTPS";
    Note(c, t, whole, in.top + 40, note);
    weather_credit::Link(ui, Ui::Id("set.weather.credit"), Rect(whole.left, in.top+58, Width(whole), 16), t.accentHi, live, 10.f, Align::Left, L"Forecasts and city search by Open-Meteo");
}

void ShelfIntake(PageCtx& p, const D2D1_RECT_F& r, bool live) { // what the shelf takes in, and whether it outlasts a restart
    Ui& ui = p.ui;
    Canvas& c = ui.C();
    const Theme& t = p.shell;
    Model& m = p.m;
    D2D1_RECT_F in = Box(c, t, r, L"Shelf");
    if (SwitchRow(ui, t, "set.shelf.cap", Rect(in.left, in.top, Width(in), kRowH), L"Remember copied items", m.shelfCapture != 0, live)) {
        Flip(m, m.shelfCapture, L"ShelfCapture");
        m.SyncShelf(); // starts or stops listening right away
    }
    bool keep = m.shelf.Keep();
    if (SwitchRow(ui, t, "set.shelf.keep", Rect(in.left, in.top + kRowH, Width(in), kRowH), L"Keep after restart, encrypted", keep, live)) m.shelf.SetKeep(!keep);
    if (SwitchRow(ui, t, "set.shelf.wipe", Rect(in.left, in.top + 2 * kRowH, Width(in), kRowH), L"Clear unpinned at each start", m.shelfClearStart != 0, live && keep, keep)) {
        Flip(m, m.shelfClearStart, L"ShelfClearStart");
        m.SyncShelf();
    }
    if(m.shelfCapture) {
        c.Text(L"Private-marked and common secrets skipped",Rect(in.left,in.top+3*kRowH,Width(in),14),Weight::Regular,10.5f,t.textDim);
        c.Text(L"Not all sensitive clips can be detected.",Rect(in.left,in.top+3*kRowH+14,Width(in),14),Weight::Regular,10.5f,t.textDim);
    } else Note(c, t, in, in.top + 3 * kRowH + 2, L"Off: only what you drop on it");
}

void ShelfHistory(PageCtx& p, const D2D1_RECT_F& r, bool live) { // how much the shelf keeps, and for how long
    Ui& ui = p.ui;
    Canvas& c = ui.C();
    const Theme& t = p.shell;
    Model& m = p.m;
    D2D1_RECT_F in = Box(c, t, r, L"Shelf history");
    constexpr int lo = sys::Shelf::kHistMin, hi = sys::Shelf::kHistMax, step = sys::Shelf::kHistStep;
    float v = (m.shelfHistory - lo) / (float)(hi - lo);
    bool done = false;
    if (Knob(ui, t, Ui::Id("set.shelf.hist"), Rect(in.left, in.top + 2, Width(in), kSlideH), L"Keep up to", std::to_wstring(m.shelfHistory) + L" cards", v, live, done,
             (float)step / (hi - lo)))
        m.shelfHistory = lo + (int)std::lround(v * (hi - lo) / step) * step;
    if (done) {
        m.SetPref(m.shelfHistory, L"ShelfHistory", m.shelfHistory);
        m.SyncShelf(); // trimmed on let go, never mid-drag
    }
    c.Text(L"Delete after", Rect(in.left, in.top + kSlideH + 2, Width(in), 16), Weight::Regular, 11.5f, t.text);
    static const wchar_t* const kAges[sys::Shelf::kExpireNever + 1] = {L"1 h", L"6 h", L"24 h", L"7 d", L"Never"};
    int pick = Segmented(ui, t, "set.shelf.age", Rect(in.left, in.top + kSlideH + 19, Width(in), kKnobH + 4), kAges, sys::Shelf::kExpireNever + 1, m.shelfExpire, live);
    if (pick >= 0) {
        m.SetPref(m.shelfExpire, L"ShelfExpire", pick);
        m.SyncShelf();
    }
    Note(c, t, in, in.top + kSlideH + kKnobH + 27, L"Pinned and noted cards always stay");
}

void Backup(PageCtx& p, const D2D1_RECT_F& r, bool live) { // export, import, start over
    Ui& ui = p.ui;
    Canvas& c = ui.C();
    const Theme& t = p.shell;
    D2D1_RECT_F in = Box(c, t, r, L"Backup");
    float bw = (Width(in) - 8) / 2;
    static HWND host = nullptr; // the dialogs and the restart live there; looked up once, not every frame
    if (!IsWindow(host)) host = FindWindowW(L"CoveHost", nullptr);
    if (Act(ui, t, Ui::Id("set.export"), Rect(in.left, in.top + 2, bw, 30), L"Export…", false, false, live) && host) {
        p.wantClose = true;
        PostMessageW(host, WM_COMMAND, tray::kExport, 0);
    }
    if (Act(ui, t, Ui::Id("set.import"), Rect(in.left + bw + 8, in.top + 2, bw, 30), L"Import…", false, false, live) && host) {
        p.wantClose = true;
        PostMessageW(host, WM_COMMAND, tray::kImport, 0);
    }
    D2D1_RECT_F reset = Rect(in.left, in.top + 42, Width(in), 30); // held, like shut down: nothing to undo it
    uint32_t id = Ui::Id("set.reset");
    float progress = 0;
    bool fire = live && ui.Hold(id, reset, kHoldSec, progress);
    bool hover = live && Inside(reset, ui.In().mouse);
    float rad = Height(reset) / 2;
    c.Fill(reset, rad, t.track.Mix(kDanger.Alpha(0.25f), hover ? 1.0f : 0.4f));
    if (progress > 0) c.Fill({reset.left, reset.top, reset.left + Width(reset) * progress, reset.bottom}, rad, kDanger.Alpha(0.55f));
    c.Stroke(reset, rad, kDanger.Alpha(hover ? 0.8f : 0.4f), 1);
    c.Text(progress > 0 ? L"Keep holding…" : hover ? L"Hold to reset every setting" : L"Reset to defaults", reset, Weight::Medium, 12, hover ? t.text : t.textDim, Align::Center);
    if (fire && host) PostMessageW(host, WM_COMMAND, tray::kReset, 0); // cove restarts on its defaults
}

constexpr wchar_t kIssues[] = L"https://github.com/Icetist/Astraeus"; // never prefilled: a report only travels if the user pastes it
constexpr double kCopiedSec = 2.5; // how long the button says what happened

void Problem(PageCtx& p, const D2D1_RECT_F& r, bool live) { // a report for the clipboard, and where to take it; nothing is sent from here
    Ui& ui = p.ui;
    Canvas& c = ui.C();
    const Theme& t = p.shell;
    D2D1_RECT_F in = Box(c, t, r, L"Report a problem");
    float bw = (Width(in) - 8) / 2;
    static double copiedAt = -10;
    static bool copyOk = false;
    bool told = ui.Now() - copiedAt < kCopiedSec;
    if (told) ui.Wake(); // it has to turn back with nothing else going on
    const wchar_t* label = !told ? L"Copy report" : copyOk ? L"Copied" : L"Couldn't copy";
    if (Act(ui, t, Ui::Id("set.report"), Rect(in.left, in.top + 2, bw, 30), label, true, false, live)) {
        copyOk = sys::CopyText(sys::ProblemReport(NowPlaying(p.m)));
        copiedAt = ui.Now();
    }
    if (Act(ui, t, Ui::Id("set.report.open"), Rect(in.left + bw + 8, in.top + 2, bw, 30), L"Upstream source", false, false, live)) {
        p.wantClose = true;
        sys::OpenUri(kIssues);
    }
    Note(c, t, in, in.top + 42, L"Version, PC specs, main settings, recent log,");
    Note(c, t, in, in.top + 42 + kNoteH, L"with your name taken out. Nothing is sent:");
    Note(c, t, in, in.top + 42 + 2 * kNoteH, L"read it, then paste it where you choose.");
}

constexpr float kFieldH = 30; // the code card's field
constexpr double kShakeSec = 0.32; // a wrong code: a short shake, then still
constexpr float kShakeAmp = 5, kShakeHz = 4.5f;
constexpr double kFlashSec = 1.1; // the outline after a check: green or red, easing back to plain
constexpr float kFlashW = 2, kHaloGrow = 7, kHaloAlpha = 0.4f; // the ring that blooms out from it as it fades
const Color kRight = Color::Rgb(0x34C759);

void Code(PageCtx& p, const D2D1_RECT_F& r, bool live) { // a plain field: enter checks it, and it clears either way
    Ui& ui = p.ui;
    Canvas& c = ui.C();
    const Theme& t = p.shell;
    Entry& e = Entry::Get();
    D2D1_RECT_F in = Box(c, t, r, L"Code");
    if (e.Settle(ui.Now())) ui.KeepAlive(); // a check running: frames enough to see it land
    float since = (float)(ui.Now() - e.wrongAt), shake = 0;
    if (since < kShakeSec) {
        shake = kShakeAmp * std::sin(since * kShakeHz * 2 * kPi) * (1 - since / (float)kShakeSec);
        ui.Wake();
    }
    D2D1_RECT_F home = Rect(in.left, in.top + 2, Width(in), kFieldH), field = Rect(in.left + shake, in.top + 2, Width(in), kFieldH);
    Ui::Hit h = live ? ui.Button(Ui::Id("set.code"), home) : Ui::Hit{};
    bool right = e.rightAt > e.wrongAt; // the last answer
    float after = (float)(ui.Now() - (right ? e.rightAt : e.wrongAt)), flash = after < kFlashSec ? 1 - after / (float)kFlashSec : 0;
    flash *= flash; // quick to show, slow to let go
    Color said = right ? kRight : kDanger;
    if (flash > 0.001f) {
        ui.Wake();
        float grow = kHaloGrow * (1 - flash); // a ring breathes out from the field and fades as it goes
        c.Stroke(Inset(field, -grow, -grow), kFieldH / 2 + grow, said.Alpha(kHaloAlpha * flash), 1.5f);
    }
    c.Fill(field, kFieldH / 2, t.track.Alpha(0.7f));
    if (flash > 0.001f) c.Fill(field, kFieldH / 2, said.Alpha(0.08f * flash)); // and a breath of the color inside
    Color edge = e.focus ? t.accent : h.hover ? t.text.Alpha(0.4f) : t.hairTop;
    c.Stroke(field, kFieldH / 2, edge.Mix(said, flash), (e.focus ? 1.5f : 1) + (kFlashW - 1) * flash);
    D2D1_RECT_F text = {field.left + 14, field.top, field.right - 30, field.bottom};
    if (e.focus) {
        float wdt = e.text.empty() ? 0 : c.TextOnce(e.text, text, Weight::Regular, 12, t.text); // shown as typed, never cached
        if (std::fmod(ui.Now(), 1.0) < 0.55) c.Line({text.left + wdt + 1.5f, field.top + 8}, {text.left + wdt + 1.5f, field.bottom - 8}, t.text, 1.5f); // caret
        ui.KeepAlive();
        if (ui.In().pressed && !Inside(home, ui.In().mouse)) e.Drop(); // clicked away: nothing kept
    }
    if (e.Working()) Spinner(c, {field.right - 16, (field.top + field.bottom) / 2}, 6, t.textDim, ui.Now());
    if (h.clicked && !e.focus) e.focus = true;
}

constexpr float kAccessWide = 520; // at least this wide: its two groups side by side
constexpr float kAccessSeg = 16 + 28 + 6, kAccessLeft = kAccessSeg + kRowH + kSlideH + 8, kAccessRight = 2 * kRowH + 4 + 4 * kNoteH + 4; // their heights
float AccessH(float w) { return kBoxChrome + (w - 24 >= kAccessWide ? (std::max)(kAccessLeft, kAccessRight) : kAccessLeft + kAccessRight + 6); }

void Accessibility(PageCtx& p, const D2D1_RECT_F& r, bool live) { // for eyes that need more, and for hands and ears instead of the mouse
    Ui& ui = p.ui;
    Canvas& c = ui.C();
    const Theme& t = p.shell;
    Model& m = p.m;
    D2D1_RECT_F in = Box(c, t, r, L"Accessibility");
    bool wide = Width(in) >= kAccessWide;
    float colW = wide ? (Width(in) - 20) / 2 : Width(in);
    c.Text(L"High contrast", Rect(in.left, in.top, colW, 16), Weight::Regular, 11.5f, t.text);
    static const wchar_t* const kModes[] = {L"With Windows", L"On", L"Off"};
    int pick = Segmented(ui, t, "set.a11y.hc", Rect(in.left, in.top + 16, colW, 28), kModes, 3, m.a11yContrast, live);
    if (pick >= 0) m.SetPref(m.a11yContrast, L"A11yContrast", pick);
    float y = in.top + kAccessSeg;
    if (SwitchRow(ui, t, "set.a11y.follow", Rect(in.left, y, colW, kRowH), L"Follow Windows text size", m.a11yFollow != 0, live)) Flip(m, m.a11yFollow, L"A11yFollowText");
    y += kRowH;
    static int textDrag = -1; // shown while dragging, applied on release, as the display size: the panel resizing under the mouse would fight the drag
    uint32_t tid = Ui::Id("set.a11y.text");
    if (!ui.IsActive(tid)) textDrag = -1;
    constexpr int kTextStep = 10;
    int shown = textDrag >= 0 ? textDrag : m.a11yText;
    float v = (shown - Model::kTextMin) / (float)(Model::kTextMax - Model::kTextMin);
    bool done = false;
    if (Knob(ui, t, tid, Rect(in.left, y, colW, kSlideH), L"Text size", std::to_wstring(shown) + L"%", v, live, done, (float)kTextStep / (Model::kTextMax - Model::kTextMin)))
        textDrag = Model::kTextMin + (int)std::lround(v * (Model::kTextMax - Model::kTextMin) / kTextStep) * kTextStep;
    if (done && textDrag >= 0) {
        m.SetPref(m.a11yText, L"A11yText", textDrag);
        textDrag = -1;
    }
    float x = wide ? in.left + colW + 20 : in.left;
    y = wide ? in.top : y + kSlideH + 14;
    if (SwitchRow(ui, t, "set.a11y.keys", Rect(x, y, colW, kRowH), L"Keyboard navigation", m.a11yKeys != 0, live)) Flip(m, m.a11yKeys, L"A11yKeys");
    y += kRowH;
    if (SwitchRow(ui, t, "set.a11y.reader", Rect(x, y, colW, kRowH), L"Screen reader support", m.a11yReader != 0, live)) Flip(m, m.a11yReader, L"A11yReader");
    y += kRowH + 4;
    D2D1_RECT_F notes = Rect(x, 0, colW, 0);
    Note(c, t, notes, y, L"Open with the shortcut, then Tab moves, Enter presses,");
    Note(c, t, notes, y + kNoteH, L"arrows adjust, S opens settings, Esc steps back");
    Note(c, t, notes, y + 2 * kNoteH, L"Ctrl+Alt+Shift+D: the keyboard into a dashboard");
    Note(c, t, notes, y + 3 * kNoteH, L"For Narrator, NVDA and JAWS; nothing runs without one");
}

constexpr float kAdvRow = 150; // its cards: room for a slider and its notes
constexpr float kCodeRow = 76;
constexpr float kUpdBtnH = 30; // the update card under advanced, and its button
constexpr float kNotesBtnW = 112; // what's new, at the card's other end
constexpr float kUpdH = kBoxChrome + kUpdBtnH;

void Updates(PageCtx& p, const D2D1_RECT_F& r, bool live) { // the version, and a check right now: the tray menu's row, here too
    Ui& ui = p.ui;
    Canvas& c = ui.C();
    const Theme& t = p.shell;
    D2D1_RECT_F in = Box(c, t, r, L"Cove");
    c.Text(L"Cove  " APP_VER_W L"     /     Local build", in, Weight::Medium, 14, t.text);
    if (Act(ui, t, Ui::Id("set.notes"), Rect(in.right - kNotesBtnW, in.top, kNotesBtnW, kUpdBtnH), L"What\x2019s new", false, false, live)) p.m.notesAsk = true;
}

float DevicePreferences(PageCtx& p, const D2D1_RECT_F& area, bool live, int cols) { // power, weather, volume keys, backup, display size, the live page's options, the code; returns its full height
    float cw = (Width(area) - (cols - 1) * kPrefGap) / cols, y = area.top;
    int n = 0;
    auto next = [&] {
        D2D1_RECT_F r = Rect(area.left + (n % cols) * (cw + kPrefGap), y + (n / cols) * (kAdvRow + kPrefGap), cw, kAdvRow);
        ++n;
        return r;
    };
    if (!p.m.contextualIsland) PanelOpts(p, next(), live); // pinned and floating, for either layout
    if (p.m.portable) Power(p, next(), live);
    Weather(p, next(), live);
    Backup(p, next(), live);
    Display(p, next(), live); // the two sizes side by side
    Opening(p, next(), live); // how the closed island opens: anywhere, then over apps
    Apps(p, next(), live);
    FullBtns(p, next(), live);
    ShelfIntake(p, next(), live); // the shelf's intake and its history, side by side
    ShelfHistory(p, next(), live);
    OverFullscreen(p, next(), live);
    Problem(p, next(), live);
    y +=((n + cols - 1) / cols) * (kAdvRow + kPrefGap);
    if (!p.m.portable) {
        InlineInfo(p, Rect(area.left,y,Width(area),kInlineInfoH), L"Power", L"Battery options are available on laptops.");
        y += kInlineInfoH + 4;
    }
    InlineInfo(p, Rect(area.left,y,Width(area),kEditedInfoH), L"Volume and brightness",
               L"Hardware keys use Windows popups.", L"Both levels are available in Controls.");
    y += kEditedInfoH + kPrefGap;
    float ah = AccessH(Width(area));
    Accessibility(p, Rect(area.left, y, Width(area), ah), live);
    y += ah + kPrefGap;
    Code(p, Rect(area.left, y, Width(area), kCodeRow), live); // always last
    y += kCodeRow + kPrefGap;
    return y - area.top;
}

}

namespace {
constexpr float kLiveGap = 16; // between the switches when they sit side by side

float LivePillsH(bool tall) { return kBoxChrome + (tall ? 3 : 1) * kRowH; }

void LivePills(PageCtx& p, const D2D1_RECT_F& r, bool live, bool tall) { // pills that follow what's happening: a meeting, the mic and camera, a download
    Model& m = p.m;
    D2D1_RECT_F in = Box(p.ui.C(), p.shell, r, L"Live pills");
    struct Row {
        const char* id;
        const wchar_t* label;
        int* field;
        const wchar_t* key;
    };
    const Row rows[] = {{"set.live.meet", L"Meeting reminders", &m.meetPill, L"MeetPill"},
                        {"set.live.inuse", L"Mic and camera in use", &m.inusePill, L"InUsePill"},
                        {"set.live.dl", L"Downloads as they come", &m.downloadPill, L"DownloadPill"}};
    float cw = (Width(in) - 2 * kLiveGap) / 3;
    for (int i = 0; i < 3; ++i) {
        D2D1_RECT_F row = tall ? Rect(in.left, in.top + i * kRowH, Width(in), kRowH) : Rect(in.left + i * (cw + kLiveGap), in.top, cw, kRowH);
        if (SwitchRow(p.ui, p.shell, rows[i].id, row, rows[i].label, *rows[i].field != 0, live)) {
            Flip(m, *rows[i].field, rows[i].key);
            m.SyncLive(); // a watcher starts or stops with its switch
        }
    }
}
}

void UnfoldAdvanced() {} // Search targets are always available; no legacy folded pane.

float DrawPrefs(PageCtx& p, const D2D1_RECT_F& area, bool live, bool tall) {
    int cols = tall ? 1 : 2;
    float cw = (Width(area) - (cols - 1) * kPrefGap) / cols, y = area.top;
    int n = 0;
    auto next = [&] { // the next card's place, filling rows left to right
        D2D1_RECT_F r = Rect(area.left + (n % cols) * (cw + kPrefGap), y + (n / cols) * (kPrefRow + kPrefGap), cw, kPrefRow);
        ++n;
        return r;
    };
    if (p.m.contextualIsland) {
        constexpr float editorH=kBoxChrome+30;
        DeskCard(p,Rect(area.left,y,Width(area),editorH),live);
        y+=editorH+kPrefGap;
    } else {
        Pill(p, next(), live);
        DeskCard(p, next(), live);
        y += ((n + cols - 1) / cols) * (kPrefRow + kPrefGap);
        n = 0;
        Edited(p, Rect(area.left, y, Width(area), kEditedInfoH));
        y += kEditedInfoH + kPrefGap;
    }
    LivePills(p, Rect(area.left, y, Width(area), LivePillsH(tall)), live, tall);
    y += LivePillsH(tall) + kPrefGap;
    Dashboard(p, Rect(area.left, y, Width(area), kPrefRow), live);
    y += kPrefRow + kPrefGap;
    Media(p, next(), live);
    Fullscreen(p, next(), live);
    y += ((n + cols - 1) / cols) * (kPrefRow + kPrefGap);

    // All settings live in a single scrollable catalogue, grouped by purpose.
    p.ui.C().Text(L"DEVICE & PRIVACY",Rect(area.left+6,y,Width(area)-12,24),Weight::Semi,11.5f,p.shell.textDim);
    y+=30;
    y += DevicePreferences(p,{area.left,y,area.right,area.bottom},live,cols);
    Updates(p, Rect(area.left, y, Width(area), kUpdH), live); // under advanced, open or folded
    y += kUpdH + kPrefGap;
    Tour(p, Rect(area.left, y, Width(area), kTourH), live);
    y += kTourH + kPrefGap;
    return y - area.top;
}
