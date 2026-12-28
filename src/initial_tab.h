#pragma once
#include <array>
#include <cstddef>

namespace cove {
// Stable indices of the six ordinary Cove tabs, not legacy rail positions.
// Page IDs are asserted against Model in model.cpp.
inline constexpr std::array<int,6> kInitialTabPages={0,9,5,10,14,12};
inline constexpr int kInitialTabUnset=-2147483647;
constexpr int NormalizeInitialTab(int choice) {
    return choice>=0 && choice<static_cast<int>(kInitialTabPages.size())?choice:0;
}
constexpr int InitialTabPage(int choice) { return kInitialTabPages[NormalizeInitialTab(choice)]; }
constexpr int InitialTabFromLegacy(int page) {
    for(std::size_t i=0;i<kInitialTabPages.size();++i)
        if(kInitialTabPages[i]==page)return static_cast<int>(i);
    return 0;
}
constexpr int ReadInitialTab(int pref,int legacyPage) {
    // Migrate only the explicitly picked old DefaultPage, never LastPage.
    return pref==kInitialTabUnset?InitialTabFromLegacy(legacyPage):NormalizeInitialTab(pref);
}
}
