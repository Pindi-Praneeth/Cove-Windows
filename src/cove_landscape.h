#pragma once
// A clock drawn directly on the D2D surface. Rebuild the ridge paths only on resize.
#include "pages.h"
#include "weather_landscape_motion.h"
#include "weather_credit.h"
#include <cmath>
namespace cove {
inline void Landscape(PageCtx &p, D2D1_RECT_F r) {
    auto &c = p.ui.C();
    auto &t = p.shell;
    float w = Width(r), h = Height(r);
    SYSTEMTIME st{};
    GetLocalTime(&st);
    const auto &wx = p.m.wx;
    const int code = wx.valid ? wx.code : 0;
    bool dark = wx.valid ? !wx.isDay : st.wHour < 6 || st.wHour >= 19;
    bool snow = (code >= 71 && code <= 77) || code == 85 || code == 86;
    bool rain = code >= 51 && !snow, storm = code >= 95, fog = code == 45 || code == 48;
    const bool cloudy = code >= 3;
    // A real page visit or changed forecast gets one bounded entrance, never an idle-gap restart.
    static LandscapeMotion motion;
    const auto frame = motion.Step(p.ui.Now(), p.m.pageVisit, wx.valid, code, dark,
                                   !p.m.InstantMotion() && !theme::Contrast(), !p.ui.Blocked());
    const float timeIn = frame.time, pulse = frame.pulse();
    if (frame.wake)
        p.ui.Wake();
    Color ink = Color::Rgb(0xfff8ed);
    if (theme::Contrast()) {
        c.Fill(r, 18, t.card);
        ink = t.text;
    } else {
        Color sky = Color::Rgb(dark ? 0x191b35 : 0x303848), horizon = Color::Rgb(dark ? 0x78596d : 0xf59b67);
        if (cloudy) {
            sky = Color::Rgb(dark ? 0x121E32 : snow ? 0x55748D : 0x253B54);
            horizon = Color::Rgb(dark ? 0x486280 : snow ? 0xC6DFED : 0x8CABBA);
            if (storm) {
                sky = Color::Rgb(0x212133);
                horizon = Color::Rgb(0x626083);
            }
        }
        // Composite the landscape once through the exact rounded card mask.
        // Independently antialiased overlapping bottom arcs used to leave a
        // one-pixel warm fringe at fractional monitor scaling.
        struct CardMask {D2D1_RECT_F rect{};ComPtr<ID2D1RoundedRectangleGeometry> geometry;};
        static CardMask mask;
        if(!mask.geometry||mask.rect.left!=r.left||mask.rect.top!=r.top||
           mask.rect.right!=r.right||mask.rect.bottom!=r.bottom){
            mask.rect=r;mask.geometry.Reset();
            gfx::D2D()->CreateRoundedRectangleGeometry(D2D1::RoundedRect(r,18,18),&mask.geometry);
        }
        const bool clipped=mask.geometry.Get()!=nullptr;
        if(clipped)c.Target()->PushLayer(D2D1::LayerParameters(r,mask.geometry.Get(),D2D1_ANTIALIAS_MODE_PER_PRIMITIVE),nullptr);
        c.FillV(r,clipped?0.f:18.f,sky,horizon);
        float sunX = r.left + .78f * w,
              sunY = r.top + h * (.47f - .16f * std::sin(3.14159f * (st.wHour % 12 + st.wMinute / 60.f) / 12.f));
        float rad = std::min(w * .08f, h * .17f);
        if (!cloudy) {
            // Sunlight opens softly; the moon keeps a quieter halo and a few drifting star glimmers.
            const float glow = dark ? 0.f : pulse;
            c.Dot({sunX, sunY}, rad * (1.36f + .12f * glow), ink.Alpha(.055f + .025f * glow));
            c.Dot({sunX, sunY}, rad * (1.15f + .04f * glow), ink.Alpha(.095f + .025f * glow));
            c.Dot({sunX, sunY}, rad, Color::Rgb(dark ? 0xe7e2ea : 0xffdc99));
            if (dark) {
                c.Dot({sunX + rad * .41f, sunY - rad * .28f}, rad * .83f, sky.Mix(horizon, .25f));
                for (int i = 0; i < 23; i++) {
                    const float shimmer = i % 4 == 0 ? pulse * .15f * std::sin(timeIn * 1.1f + i) : 0.f;
                    c.Dot({r.left + w * (.46f + (i * 73 % 47) / 100.f), r.top + h * (.09f + (i * 23 % 33) / 100.f)},
                          i % 4 ? .7f : 1.05f, ink.Alpha(.64f + shimmer));
                }
            }
        }
        if (code > 0) {
            // A few wisps for partly cloudy, denser banks for fog/storm. Ease to rest.
            const float progress = timeIn / LandscapeMotion::duration;
            const float drift = LandscapeMotion::duration * progress * progress * (3.f - 2.f * progress);
            for (int j = 0; j < (cloudy ? 5 : code == 1 ? 2 : 3); ++j) {
                float width = w * (j % 2 ? .20f : .30f);
                float x = r.left + w * (.32f + .086f * j) + drift * (j % 2 == 0 ? 2.2f : -1.3f);
                float y = r.top + h * (.15f + .067f * j);
                // A slow cloud glow suggests distant thunder without a lightning flash.
                const float opacity = fog ? .22f : storm ? .11f + .025f * pulse : .11f;
                c.Fill(Rect(x, y, width, 3.f + j), 4, ink.Alpha(opacity));
            }
        }
        struct Hills {
            float w = 0, h = 0;
            ComPtr<ID2D1PathGeometry> path[4];
        };
        static Hills cache;
        if (w != cache.w || h != cache.h) {
            cache.w = w;
            cache.h = h;
            for (int i = 0; i < 4; i++) {
                auto &path = cache.path[i];
                path.Reset();
                ComPtr<ID2D1GeometrySink> sink;
                if (FAILED(gfx::D2D()->CreatePathGeometry(&path)) || FAILED(path->Open(&sink))) {
                    path.Reset();
                    continue;
                }
                sink->BeginFigure({0, h}, D2D1_FIGURE_BEGIN_FILLED);
                for (int k = 0; k <= 180; k++) {
                    float x = k / 180.f;
                    float y = .49f + i * .088f + .096f * std::sin(5 * x + i * 1.5f) + .049f * std::cos(10 * x + i * 3.f) +
                              .014f * std::sin(41 * x + i) + .007f * std::cos(101 * x + i);
                    sink->AddLine({w * x, std::min(h, h * y)});
                }
                sink->AddLine({w,h});
                sink->AddLine({0,h});
                sink->EndFigure(D2D1_FIGURE_END_CLOSED);
                if (FAILED(sink->Close()))
                    path.Reset();
            }
        }
        D2D1_MATRIX_3X2_F prev;
        c.Target()->GetTransform(&prev);
        c.Target()->SetTransform(D2D1::Matrix3x2F::Translation(r.left, r.top) * prev);
        for (int i = 0; i < 4; i++)
            if (clipped&&cache.path[i])
                c.FillGeometry(cache.path[i].Get(), Color::Rgb(0x111824).Mix(horizon, .56f - i * .17f), true);
        c.Target()->SetTransform(prev);
        if (rain || snow) {
            for (int i = 0; i < (snow ? 42 : 58); i++) {
                float depth = .55f + .4f * (i % 7) / 6.f;
                float u = std::fmod(i * .618034f + (snow ? .12f : .86f) * timeIn * depth, 1.f);
                float x =
                    r.left + 23 + ((i * 113) % 211) / 211.f * (w - 46) + (snow ? 8 * std::sin(i * .55f + timeIn) : 9 - 15 * u);
                float y = r.top + 13 + u * (h - 37);
                auto tint = Color::Rgb(0xDEEEFF, (snow ? .85f : .56f) * depth * std::min(1.f, 7 * std::min(u, 1 - u)));
                if (snow)
                    c.Dot({x, y}, depth * 2.3f, tint);
                else
                    c.Line({x, y}, {x - 2.7f * depth, y + 10 * depth}, tint, depth * 1.4f);
            }
        }
        if(clipped){
            c.FillH(r,0,Color::Rgb(0x121825,.76f),Color::Rgb(0x121825,0));
            c.Target()->PopLayer();
        }
    }
    wchar_t time[64] = {}, date[84] = {};
    GetTimeFormatW(LOCALE_USER_DEFAULT, TIME_NOSECONDS, &st, nullptr, time, 64);
    GetDateFormatW(LOCALE_USER_DEFAULT, 0, &st, L"dddd, MMMM d", date, 84);
    float left = r.left + 23, mid = r.top + h * .45f;
    c.TextSp(L"LOCAL TIME", Rect(left, mid - 54, w - 48, 20), Weight::Medium, 10.5f, ink.Alpha(.83f), 1.6f);
    float size = std::clamp(.61f * w * 46 / std::max(1.f, c.Measure(time, Weight::Medium, 46)), 26.f, 46.f);
    c.Text(time, Rect(left, mid - 34, w - 46, 57), Weight::Medium, size, ink);
    float dateRoom = w - 46;
    if (wx.valid) {
        auto temp = fmt::Temp(wx.tempC, p.m.fahr != 0);
        bool detail = w >= 405;
        auto info = detail ? std::wstring(fmt::WxText(code)) + L"  " + temp : temp;
        float maxW = .42f * w;
        float labelW = std::min(maxW, std::max(c.Measure(info, Weight::Medium, 13) + 44, c.Measure(weather_credit::kLabel, Weight::Medium, 11.f) + 45.f));
        auto box = Rect(r.right - labelW - 13, r.bottom - 44, labelW, 30);
        dateRoom = box.left - left - 8;
        // Keep the source in the landscape footer, without button chrome.
        const auto icon = frame.Icon(code, dark);
        const D2D1_POINT_2F center{box.left + 16 + icon.dx, box.top + 15 + icon.dy};
        D2D1_MATRIX_3X2_F prior{};
        if (icon.degrees != 0) {
            c.Target()->GetTransform(&prior);
            c.Target()->SetTransform(D2D1::Matrix3x2F::Rotation(icon.degrees, center) * prior);
        }
        c.Icon(fmt::WxIcon(code, wx.isDay), center, 18, ink);
        if (icon.degrees != 0) c.Target()->SetTransform(prior);
        c.Text(info, Rect(box.left + 31, box.top, labelW - 39, 16), Weight::Medium, 12, ink);
        weather_credit::Link(p.ui, Ui::Id("cv.weather.credit"), Rect(box.left + 31, box.top + 15, labelW - 35, 22), theme::Contrast() ? ink : ink.Alpha(.92f), true, 11.f);
    }
    if (c.Measure(date, Weight::Regular, 14) > dateRoom)
        GetDateFormatW(LOCALE_USER_DEFAULT, 0, &st, L"ddd, MMM d", date, 84);
    if (c.Measure(date, Weight::Regular, 14) > dateRoom)
        GetDateFormatW(LOCALE_USER_DEFAULT, DATE_SHORTDATE, &st, nullptr, date, 84);
    c.Text(date, Rect(left, mid + 25, dateRoom, 24), Weight::Regular, 14, ink.Alpha(.93f));
    if (p.ui.Button(Ui::Id("cv.clock"), r).clicked)
        p.wantPage = Model::kPgToday;
    p.ui.Name(L"Open Today");
}
} // namespace cove
