#include "deskpill.h"
#include "glyphs.h"
#include <algorithm>
#include <cmath>

DeskPill::Activities DeskPill::Available() const {
    Activities a;
    auto add = [&](Quick q) {
        if (q == selected) a.active = a.count;
        a.list[a.count++] = q;
    };
    if (model.contextualIsland) {
        if(onApp&&model.IslandMusicFor(onApp)){add(Quick::Music);return a;}
        switch (model.IslandActivity()) {
        case Model::kActTimer: add(Quick::Timer); break;
        case Model::kActFocus: add(Quick::Focus); break;
        case Model::kActWatch: add(Quick::Watch); break;
        default:
            if (model.recorder) add(Quick::Record);
            else if (model.fileJob.Busy() && model.fileJob.Now().running) add(Quick::Files);
            else if (model.IslandMusicFor(onApp)) add(Quick::Music);
            else add(Quick::Clock);
            break;
        }
        return a;
    }
    bool due = model.timerOn && !model.timerPaused && model.TimerLeft() <= 60;
    if (due) add(Quick::Timer);
    if (model.recorder) add(Quick::Record);
    if (model.timerOn && !due) add(Quick::Timer);
    if (model.focusOn) add(Quick::Focus);
    if (model.swOn || model.swAccum) add(Quick::Watch);
    if (model.fileJob.Busy() && model.fileJob.Now().running) add(Quick::Files);
    if (model.hasTrack && model.track.playing) add(Quick::Music);
    if (!a.count) add(Quick::Clock);
    return a;
}

void DeskPill::ClearQuick() {
    if (hwnd) {
        KillTimer(hwnd, 5);
        KillTimer(hwnd, kPeekDelay);
        KillTimer(hwnd, kPeekClose);
    }
    peek = {};
    peekRoom = false;
    selected = Quick::None;
    quickDown = 0;
    hot = false;
}

void DeskPill::ShowQuick(bool show) {
    if (model.contextualIsland && show) return; // no second card on hover
    if (show && (spec.edge || MW < 350)) return;
    if (show && !peekRoom) {
        peekRoom = true;
        selected = Quick::None;
        FitWindow(); // one allocation for the transition, no resizing on each frame
    }
    peek.target = show ? 100.f : 0.f;
    peek.damp = model.coveMotion == 1 ? 1.f : .86f;
    peek.stiff = (show ? 480.f : 680.f) * model.motionSpring / 100.f;
    Poke();
}

bool DeskPill::StepQuick(float dt) {
    if (!peekRoom) return false;
    if (model.contextualIsland) { peek={};peekRoom=false;selected=Quick::None;FitWindow();relay=true;return false; }
    if (model.reduceMotion || model.coveMotion == 2) peek.value = peek.target, peek.vel = 0;
    bool moving = peek.Step(dt * model.motionSpeed / 100.f);
    if (!moving && !peek.target) {
        peekRoom = false;
        selected = Quick::None;
        FitWindow();
        relay = true;
    }
    return moving;
}

DeskPill::Pose DeskPill::QuickPose(Pose p, float fade) const {
    if (!fade || model.contextualIsland) return p;
    float width = model.contextualIsland ? p.len : std::min(MW - 24, std::max(360.f, p.len));
    float x = std::clamp(p.ax, width / 2 + 12, MW - width / 2 - 12);
    p.ax += (x - p.ax) * fade;
    p.len += (width - p.len) * fade;
    p.thick += (56 - p.thick) * fade;
    return p;
}

int DeskPill::QuickHit(D2D1_POINT_2F pt) const {
    if (model.contextualIsland || Editing() || !peekRoom || peek.value < 86 || !peek.target) return 0;
    auto m = ToLocal(drawnPose, pt);
    float end = std::min(180.f, drawnPose.len / 2);
    if (std::fabs(m.y - drawnPose.thick / 2) > 19) return 0;
    if (Available().Current() == Quick::Clock) return 0;
    if (Available().Current() != Quick::Files && m.x >= end - 116 && m.x < end - 76) return 1;
    if (m.x >= end - 72 && m.x <= end - 14) return 2;
    if (m.x >= -end + 10 && m.x <= -end + 50 && Available().count > 1) return 3;
    return 0;
}

void DeskPill::QuickAction(int hit) {
    auto a = Available();
    if (hit == 3) {
        selected = a.list[(a.active + 1) % a.count];
    } else if (hit == 1 || hit == 2) {
        bool first = hit == 1;
        switch (a.Current()) {
        case Quick::Record:
            if (first && model.recorder) model.recorder->Pause(!model.recorder->Paused());
            else if (onOpen) { model.covePage = Model::kPgCapture; onOpen(); }
            break;
        case Quick::Files:
            if (onOpen) { model.covePage = Model::kPgShelf; onOpen(); }
            break;
        case Quick::Timer:
            if (first) model.TimerPause(!model.timerPaused);
            else model.ExtendTimer();
            break;
        case Quick::Focus:
            if (first) model.FocusPause(!model.focusPaused);
            else if (model.FocusLeft() > 0 && model.focusLen <= 24 * 3600000ULL - 60000) {
                model.focusLen += 60000;
                (model.focusPaused ? model.focusHeld : model.focusEnd) += 60000;
            }
            break;
        case Quick::Watch:
            if (first) model.SwToggle();
            else if (model.swOn) model.SwLap();
            break;
        case Quick::Music:
            if (first) model.media.TogglePlay();
            else if (model.track.canNext) model.media.Next();
            break;
        case Quick::Sound:
            model.SetVol(std::clamp(model.vol + (first ? -.05f : .05f), 0.f, 1.f));
            break;
        default: break;
        }
    }
    Poke();
}

void DeskPill::DrawQuick(const Theme& t, const Pose& p, float a) {
    if (a <= 0 || p.len < 300) return;
    auto& c = *canvas;
    float end = std::min(180.f, p.len / 2), cy = p.thick / 2;
    auto items = Available();
    Quick q = items.Current();
    int hover = QuickHit(input.mouse);
    int symbol = glyph::Timer;
    bool paused = false, enabled = true;
    std::wstring label, value, action = L"+1 min";
    double secs = -1, frac = -1;
    switch (q) {
    case Quick::Record:
        if (!model.recorder) return;
        symbol = glyph::Camera; label = L"Recording"; action = L"View";
        secs = std::floor(model.recorder->Seconds());
        paused = model.recorder->Paused();
        break;
    case Quick::Files: {
        auto job = model.fileJob.Now();
        symbol = glyph::Folder; label = L"File transfer"; action = L"Shelf";
        if (job.total) {
            frac = std::clamp((double)job.bytes / job.total, 0., 1.);
            value = std::to_wstring((int)(frac * 100)) + L"%";
        } else value = L"In progress";
        break;
    }
    case Quick::Timer:
        label = L"Timer"; paused = model.timerPaused; secs = std::ceil(model.TimerLeft()); frac = model.TimerFrac();
        enabled = model.TimerSeconds() <= 86340 && secs > 0;
        break;
    case Quick::Focus:
        label = model.focusBreak ? L"Break" : L"Focus"; symbol = model.focusBreak ? glyph::Coffee : glyph::Eco;
        paused = model.focusPaused; secs = std::ceil(model.FocusLeft()); frac = model.FocusFrac();
        enabled = model.focusLen <= 24 * 3600000ULL - 60000 && secs > 0;
        break;
    case Quick::Watch:
        symbol = glyph::Watch; label = L"Stopwatch"; secs = (double)(model.SwMs() / 1000);
        paused = !model.swOn; action = L"Lap"; enabled = !paused;
        break;
    case Quick::Music:
        symbol = glyph::Music; paused = !model.track.playing; label = model.track.artist.empty() ? L"Music" : model.track.artist;
        value = model.track.DisplayTitle(); enabled = model.track.canNext; action = L"Next";
        break;
    case Quick::Clock: {
        SYSTEMTIME st{};
        wchar_t clock[48]{}, day[64]{};
        GetLocalTime(&st);
        GetTimeFormatEx(LOCALE_NAME_USER_DEFAULT, TIME_NOSECONDS, &st, nullptr, clock, 48);
        GetDateFormatEx(LOCALE_NAME_USER_DEFAULT, 0, &st, L"dddd, d MMMM", day, 64, nullptr);
        if (!model.contextualIsland && FillNow() != kFillTheme) c.FillGeometry(body.Get(), t.bg.Alpha(a), true);
        c.Text(clock, Rect(-end + 14, cy - 23, 2 * end - 28, 29), Weight::Semi, 21, t.text.Alpha(a), Align::Center);
        c.Text(day, Rect(-end + 14, cy + 5, 2 * end - 28, 20), Weight::Regular, 12, t.textDim.Alpha(a), Align::Center);
        return;
    }
    case Quick::Sound:
        symbol = model.muted ? glyph::VolumeOff : glyph::VolumeUp;
        label = model.muted ? L"Muted" : L"Volume";
        value = std::to_wstring((int)std::lround(model.vol * 100)) + L"%";
        action = L"+5"; frac = model.vol;
        break;
    default: return;
    }
    if (secs >= 0) {
        auto n = (long long)secs;
        wchar_t digits[48]{};
        if (n >= 3600) swprintf_s(digits, L"%lld:%02lld:%02lld", n / 3600, n / 60 % 60, n % 60);
        else swprintf_s(digits, L"%lld:%02lld", n / 60, n % 60);
        value = digits;
    }
    if (paused && q != Quick::Music) label += L" paused";
    if (!model.contextualIsland && FillNow() != kFillTheme) c.FillGeometry(body.Get(), t.bg.Alpha(a), true);
    float x = -end + 32, w = 2 * end - 186;
    if (q == Quick::Music && model.showArt && dev && dev->cover)
        c.Art(dev->cover.Get(), dev->coverBlur.Get(), Rect(x - 17, cy - 17, 34, 34), 8, a);
    else c.Icon(symbol, {x, cy - (items.count > 1 ? 4.f : 0.f)}, 20, (hover == 3 ? t.text : t.accentHi).Alpha(a));
    if (items.count > 1)
        for (int i = 0; i < items.count; ++i)
            c.Dot({x + (i - (items.count - 1) * .5f) * 6, cy + 13}, 1.7f, (i == items.active ? t.accentHi : t.textLow).Alpha(a));
    x += 24;
    c.Text(label, Rect(x, cy - 23, w, 17), Weight::Medium, 12, t.textDim.Alpha(a));
    c.Text(value, Rect(x, cy - 9, w - (q == Quick::Music && model.vizOn ? 23.f : 0.f), 25), Weight::Semi, q == Quick::Music ? 15.f : 20.f, t.text.Alpha(a),Align::Left,q==Quick::Music?&model.track.title:nullptr);
    if (q == Quick::Music && model.vizOn) {
        for (int i = 0; i < 4; ++i) {
            float h = 3 + (model.reduceMotion || model.coveMotion == 2 ? 0 : 12 * bars[i]);
            c.Fill(Rect(x + w - 21 + i * 5, cy + 3 - h / 2, 3, h), 1.5f, t.accentHi.Alpha(a));
        }
    }
    if (frac >= 0) {
        auto line = Rect(x, cy + 18, w, 3);
        c.Fill(line, 1.5f, t.track.Alpha(a));
        line.right = x + w * anim::Clamp01((float)frac);
        if (Width(line) > 0) c.Fill(line, 1.5f, t.accent.Alpha(a));
    }
    float bx = end - 96;
    if (q != Quick::Files) c.Dot({bx, cy}, 17, t.accent.Mix(t.accentHi, hover == 1 ? .55f : 0.f).Alpha(a));
    if (q == Quick::Sound) c.Text(L"−5", Rect(bx - 17, cy - 16, 34, 32), Weight::Semi, 13, t.onAccent.Alpha(a), Align::Center);
    else if (q != Quick::Files) c.Icon(paused ? glyph::Play : glyph::Pause, {bx, cy}, 20, t.onAccent.Alpha(a), true);
    auto button = Rect(end - 72, cy - 17, 56, 34);
    c.Fill(button, 17, t.track.Mix(t.text, hover == 2 && enabled ? .1f : 0.f).Alpha(a));
    c.Text(action, button, Weight::Medium, 13, (enabled ? t.text : t.textLow).Alpha(a), Align::Center);
}

// Restrict hit testing across processes. The hidden swap-chain margin is never a mouse target.
void DeskPill::ShapeRegion(const Pose& p) {
    if (!hwnd || p.len <= 0 || p.thick <= 0) return;
    const std::array<float,10> key{p.ax,p.ay,p.angle,p.len,p.thick,p.flat,p.curve,windowView.x,windowView.y,scale};
    // Most live media presents have an unchanged native hit shape. Avoid 68
    // trig/transform/round operations without approximating even one pixel.
    if(lastRegionPoseValid && lastRegion[0].x!=LONG_MIN && key==lastRegionPose)return;
    const auto matrix = D2D1::Matrix3x2F::Rotation(p.angle)*D2D1::Matrix3x2F::Translation(p.ax-windowView.x,p.ay-windowView.y);
    const auto& transform = *D2D1::Matrix3x2F::ReinterpretBaseType(&matrix);
    POINT polygon[68]{};
    int count = 0;
    auto arc = [&](float x, float y, float radius, float start, float sweep) {
        for (int i = 0; i <= 16; ++i) {
            float angle = (start + sweep * i / 16) * .01745329252f;
            auto pt = transform.TransformPoint({x + radius * std::cos(angle), y + radius * std::sin(angle)});
            polygon[count++] = {std::lround(pt.x * scale), std::lround(pt.y * scale)};
        }
    };
    float h = p.len / 2, r = std::min(p.thick, p.len) * p.curve / 200;
    float f = std::min(10.f, r) * (p.flat * 2 - 1);
    float tr = std::max(r * (1 - p.flat * 2), .01f);
    if (f >= 0) arc(h + f, f, f, -90, -90);
    else arc(h - tr, tr, tr, -90, 90);
    arc(h - r, p.thick - r, r, 0, 90);
    arc(-h + r, p.thick - r, r, 90, 90);
    if (f >= 0) arc(-h - f, f, f, 0, -90);
    else arc(-h + tr, tr, tr, 180, 90);
    if (lastRegionPoseValid && lastRegion[0].x!=LONG_MIN && std::equal(polygon, polygon + count, lastRegion, [](POINT a, POINT b) { return a.x == b.x && a.y == b.y; })) {
        lastRegionPose=key;return;
    }
    HRGN region = CreatePolygonRgn(polygon, count, WINDING);
    if (!region) return;
    // The native region is integer-pixel; include one pixel around the path so
    // Direct2D, rather than GDI's hard edge, owns the antialias coverage.
    HRGN edge = CreatePolygonRgn(polygon, count, WINDING);
    if (edge) {
        for (POINT d : {POINT{-1,0},POINT{0,-1},POINT{1,0},POINT{0,1}}) {
            OffsetRgn(edge,d.x,d.y);
            CombineRgn(region,region,edge,RGN_OR);
            OffsetRgn(edge,-d.x,-d.y);
        }
        DeleteObject(edge);
    }
    if (SetWindowRgn(hwnd, region, FALSE)) {
        std::copy_n(polygon, count, lastRegion);
        lastRegionPose=key;lastRegionPoseValid=true;
    } else DeleteObject(region);
}
