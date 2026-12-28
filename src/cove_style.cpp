#include "model.h"

#include <algorithm>

// A small, strictly bounded appearance format. No paths, content, account or command fields.
void Model::BeginAppearancePreview() {
    if (settingsThemes) return;
    appearanceBefore = {look, customBg, accentMode, accentHex, glassTint, followSystem};
    appearancePicked = -1;
    appearancePage = 0;
    settingsThemes = true;
}

void Model::PreviewAppearance(int material, int background, int accent) {
    if (!settingsThemes || material < 0 || material > kLookChrome || material == kLookHalo) return;
    // Start from the saved appearance each time: switching between glass and solid
    // previews must not carry an unrelated tint/background into an applied preset.
    look = material;
    customBg = material == 3 ? background & 0xFFFFFF : appearanceBefore.background;
    glassTint = material == 2 ? background & 0xFFFFFF : appearanceBefore.tint;
    accentMode = 1;
    accentHex = accent & 0xFFFFFF;
    followSystem = 0;
    SyncWindowsColors();
}

void Model::RestoreAppearancePreview() {
    if (!settingsThemes) return;
    look = appearanceBefore.look;
    customBg = appearanceBefore.background;
    accentMode = appearanceBefore.accentMode;
    accentHex = appearanceBefore.accentHex;
    glassTint = appearanceBefore.tint;
    followSystem = appearanceBefore.followWindows;
    appearancePicked = -1;
    SyncWindowsColors();
    if (look == kLookHalo) PollShared();
}

void Model::EndAppearancePreview(bool apply) {
    if (!settingsThemes) return;
    if (!apply || appearancePicked < 0) RestoreAppearancePreview();
    else {
        // Only the preset's appearance fields are persisted; leave motion,
        // opacity, widgets and fonts as they were.
        if (look != appearanceBefore.look) sys::SaveNum(ThemeKey(L"Appearance").c_str(), look);
        if (customBg != appearanceBefore.background) SetPref(customBg, L"CustomBg", customBg);
        if (glassTint != appearanceBefore.tint) SetPref(glassTint, L"GlassTint", glassTint);
        if (accentMode != appearanceBefore.accentMode) SetPref(accentMode, L"AccentMode", accentMode);
        if (accentHex != appearanceBefore.accentHex) SetPref(accentHex, L"AccentHex", accentHex);
        if (followSystem != appearanceBefore.followWindows) SetPref(followSystem, L"FollowWindows", followSystem);
    }
    settingsThemes = false;
    appearancePicked = -1;
    appearancePage = 0;
}

std::wstring Model::StyleCode() const {
    std::wstring out = L"cove1";
    for (int value : {look, customBg, accentMode, accentHex, bgOpacity, glassBlur, glassTint + 1, textFace, coveMotion})
        out += L"-" + std::to_wstring(value);
    return out;
}

bool Model::LoadStyle(const std::wstring& code) {
    if (code.size() > 88 || !code.starts_with(L"cove1-")) return false;
    constexpr int limits[] = {kLookChrome, 0xffffff, kAccentWindows, 0xffffff, 100, 100, 0x1000000, 3, 2};
    int values[std::size(limits)]{};
    size_t pos = 5;
    for (size_t i = 0; i < std::size(limits); ++i) {
        if (pos >= code.size() || code[pos++] != L'-') return false;
        size_t begin = pos;
        while (pos < code.size() && code[pos] >= L'0' && code[pos] <= L'9') {
            values[i] = values[i] * 10 + (code[pos++] - L'0');
            if (values[i] > limits[i]) return false;
        }
        if (pos == begin) return false;
    }
    if (pos != code.size() || values[4] < kMinOpacity || (values[0] == kLookHalo && !halo.here)) return false;
    SetLook(values[0]);
    SetPref(customBg, L"CustomBg", values[1]);
    SetAccent(values[2], values[3]);
    SetPref(bgOpacity, L"BgOpacity", values[4]);
    SetPref(glassBlur, L"GlassBlur", values[5]);
    SetPref(glassTint, L"GlassTint", values[6] - 1);
    SetPref(textFace, L"CoveFont", values[7]);
    gfx::SetTypeface(textFace);
    SetPref(coveMotion, L"CoveMotion", values[8]);
    return true;
}
