#pragma once
#include <algorithm>
#include <cmath>

namespace cove {
struct LandscapeMotion {
    static constexpr float duration = 6.f;
    int visit = -1, previous = -1;
    bool night = false, valid = false, settled = true;
    double start = 0;

    struct IconPose { float dx=0, dy=0, degrees=0; };
    struct Frame {
        float time;
        bool wake;
        // A gentle envelope, continuous at both ends. No perpetual oscillation.
        float pulse() const {
            float t = std::clamp(time / duration, 0.f, 1.f);
            return 4.f * t * (1.f - t);
        }
        // The existing entrance owns the clock. Keep the same glyph and
        // text layout, with zero displacement and velocity at either end.
        IconPose Icon(int code, bool isNight) const {
            if (!wake) return {};
            const float p = pulse();
            const float ease = p * p;
            if (code == 0) return {0.f, -ease, (isNight ? -9.f : 24.f) * ease};
            const float sway = ease * std::sin(time * (6.2831853f / duration));
            if (code == 45 || code == 48) return {2.5f * sway, 0.f, 0.f};
            if (code <= 3) return {2.f * sway, -ease, 0.f};
            if ((code >= 71 && code <= 77) || code == 85 || code == 86)
                return {1.6f * sway, 1.2f * ease, 5.f * sway};
            if (code >= 95) return {0.f, -ease, 6.f * sway};
            return {-.6f * ease, 1.6f * ease, 0.f};
        }
    };

    Frame Step(double now, int pageVisit, bool forecastValid, int code, bool dark, bool allowed, bool visible = true) {
        // Covered or retracting pages must not consume the next real visit or request frames.
        if (!visible)
            return {duration, false};
        if (pageVisit != visit || code != previous || dark != night || forecastValid != valid) {
            visit = pageVisit;
            previous = code;
            night = dark;
            valid = forecastValid;
            start = now;
            settled = false;
        }
        // A disabled or expired entrance stays settled until a real visit/forecast change.
        if (!allowed || !valid || now < start || now - start >= duration)
            settled = true;
        if (settled)
            return {duration, false};
        return {static_cast<float>(now - start), true};
    }
};
} // namespace cove
