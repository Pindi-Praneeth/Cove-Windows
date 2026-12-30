#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace cove {
// Match w::Chip's 10 DIP inner text inset, plus 2 DIP breathing room on
// either side and round the measured glyph advance up to a whole DIP.
// Never shrink text in order to keep a single row.
inline constexpr float kShelfChipInset=10.f, kShelfChipSlack=4.f;
inline constexpr float kShelfChipHeight=26.f, kShelfChipGap=6.f;

// Stable footer targets, no text or hover action can overlap.
inline constexpr float kShelfCardAction=24.f,kShelfActionGap=4.f,kShelfActionEdge=4.f;
struct ShelfCardLanes{float metadataRight,removeLeft,previewLeft;};
inline constexpr ShelfCardLanes ShelfCardActions(float right){
    const float preview=right-kShelfActionEdge-kShelfCardAction;
    const float remove=preview-kShelfActionGap-kShelfCardAction;
    return {remove-kShelfActionGap,remove,preview};
}

inline float ShelfChipWidth(float measured) {
    return std::ceil(std::max(0.f,measured))+2*kShelfChipInset+kShelfChipSlack;
}

template<std::size_t N>
float ShelfChipRowWidth(const std::array<float,N>& measured) {
    float width=0;
    for (std::size_t i=0;i<N;++i) width+=ShelfChipWidth(measured[i])+(i?kShelfChipGap:0.f);
    return width;
}

// The virtual document stack reserves a fixed rail lane at every breakpoint.
inline constexpr float kShelfDocTileMin=108.f,kShelfDocGap=10.f,kShelfDocRail=14.f;
inline int ShelfDocumentColumns(float available){
    return std::clamp(static_cast<int>((available-kShelfDocRail+kShelfDocGap)/(kShelfDocTileMin+kShelfDocGap)),1,3);
}

struct ShelfChipSlot { float x=0,y=0,width=0; };
template<std::size_t N>
struct ShelfChipLayout {
    std::array<ShelfChipSlot,N> slots{};
    float height=0;
};
template<std::size_t N>
ShelfChipLayout<N> PlaceShelfChips(const std::array<float,N>& measured,float available) {
    ShelfChipLayout<N> result{};
    float x=0,y=0;
    for(std::size_t i=0;i<N;++i){
        // Supported panel widths fit each label at full size; a pathological
        // viewport narrower than a single chip still cannot draw out of bounds.
        const float width=std::min(ShelfChipWidth(measured[i]),std::max(0.f,available));
        if(x>0 && x+width>available){x=0;y+=kShelfChipHeight+kShelfChipGap;}
        result.slots[i]={x,y,width};
        x+=width+kShelfChipGap;
        result.height=y+kShelfChipHeight;
    }
    return result;
}
}
