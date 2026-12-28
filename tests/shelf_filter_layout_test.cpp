#include "../src/shelf_filter_layout.h"
#include <cassert>
#include <array>
#include <iostream>

int main(){
    using namespace cove;
    const std::array<float,7> base={14.2f,23.8f,26.7f,38.5f,22.3f,33.4f,26.6f};
    for(float factor:{1.f,1.25f,1.5f,1.75f,2.f}){
        auto widths=base;
        for(float& width:widths)width*=factor;
        const float need=ShelfChipRowWidth(widths);
        const auto exact=PlaceShelfChips(widths,need);
        assert(exact.height==kShelfChipHeight);
        assert(PlaceShelfChips(widths,need-1).height>kShelfChipHeight);
        for(float available:{284.f,320.f,364.f,400.f,550.f,800.f,need}){
            const auto layout=PlaceShelfChips(widths,available);
            assert(layout.height>=kShelfChipHeight && layout.height<=7*kShelfChipHeight+6*kShelfChipGap);
            for(std::size_t i=0;i<widths.size();++i){
                const auto& slot=layout.slots[i];
                assert(slot.width-2*kShelfChipInset>=widths[i]+kShelfChipSlack);
                assert(slot.x>=0 && slot.x+slot.width<=available && slot.y>=0);
                assert(slot.y+kShelfChipHeight<=layout.height);
                if(i){
                    const auto& prev=layout.slots[i-1];
                    assert(slot.y>prev.y || slot.x>=prev.x+prev.width+kShelfChipGap);
                    if(slot.y>prev.y)assert(slot.x==0 && slot.y==prev.y+kShelfChipHeight+kShelfChipGap);
                }
            }
        }
    }
    assert(ShelfDocumentColumns(734.f)==3);
    assert(ShelfDocumentColumns(252.f)==2);
    assert(ShelfDocumentColumns(180.f)==1);
    for(float width=90.f;width<=800.f;width+=1.f){
        const int columns=ShelfDocumentColumns(width);
        const float tile=(width-kShelfDocRail-(columns-1)*kShelfDocGap)/columns;
        assert(columns>=1&&columns<=3);
        assert(columns==1||tile>=kShelfDocTileMin);
        assert(tile*columns+(columns-1)*kShelfDocGap+kShelfDocRail<=width+.001f);
    }
    std::cout<<"Shelf measured labels, padding, exact-fit threshold, wrapping and document stack columns passed\n";
}
