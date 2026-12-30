#include "../src/shelf_filter_layout.h"
#include "../src/shelf_marquee.h"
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
    for(float right:{108.f,140.f,200.f,360.f}){
        const auto lane=ShelfCardActions(right);
        assert(lane.metadataRight>10.f);
        assert(lane.metadataRight+kShelfActionGap<=lane.removeLeft);
        assert(lane.removeLeft+kShelfCardAction+kShelfActionGap<=lane.previewLeft);
        assert(lane.previewLeft+kShelfCardAction+kShelfActionEdge==right);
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
    {
        using namespace cove::shelfselect;
        const Box view{10,20,300,200};
        const std::vector<Tile> tiles={{1,{10,20,145,100}},{2,{155,20,290,100}},{3,{10,110,145,200}}};
        assert(!CanStart(view,{30,40},tiles,false));
        assert(CanStart(view,{150,105},tiles,true));
        assert(!CanStart(view,{295,80},tiles,true));
        assert(!CanStart(view,{150,10},tiles,false));
        Selection chosen={3};Gesture g;
        g.Begin(view,{150,105},chosen,false);
        assert(g.Advance({0,-100},chosen,tiles,false));
        assert(chosen==Selection{1}&&g.Rect().l==10&&g.Rect().t==20);
        g.Cancel(chosen);assert(chosen==Selection{3}&&!g.active);
        g.Begin(view,{150,105},chosen,true);
        assert(g.Advance({290,30},chosen,tiles,false));
        assert((chosen==Selection{2,3}));
        g.Advance({153,106},chosen,tiles,true);assert(chosen==Selection{3});g.End();
        g.Begin(view,{150,105},chosen,false);g.Advance({151,106},chosen,tiles,true);
        assert(chosen.empty());g.End();
        Toggle(chosen,2);Toggle(chosen,2);assert(chosen.empty());
        PickRange(chosen,{1,2,3,4},2,4,false);assert((chosen==Selection{2,3,4}));
        PickRange(chosen,{1,2,3,4},4,1,true);assert(chosen.size()==4);
        assert(Intersects({1,1,5,5},{4,4,7,7})&&!Intersects({1,1,5,5},{5,5,7,7}));
        assert(CanStart(view,{30,40},tiles,false,true)); // Select permits starting on a card
        assert(!CanStart(view,{295,80},tiles,true,true)); // rail still owns its lane
        assert(HitTile({30,40},tiles,100)==3);
        chosen.clear();g.Begin(view,{30,40},chosen,false,0,1);
        g.Advance({30,40},chosen,tiles,true,0);assert(chosen==Selection{1});g.End();
        g.Begin(view,{30,40},chosen,false,0,1);
        g.Advance({30,40},chosen,tiles,true,0);assert(chosen.empty());g.End();
        const std::vector<Tile> longGrid={{1,{10,20,145,100}},{2,{10,110,145,190}},
            {3,{10,200,145,280}},{4,{10,290,145,370}}};
        g.Begin(view,{20,35},chosen,false,0,1);
        g.Advance({140,195},chosen,longGrid,false,0);
        assert((chosen==Selection{1,2}));
        float scroll=0;
        // Same stationary pointer, independent of frame count, selects new rows.
        for(int i=0;i<60;++i)scroll=EdgeScroll(view,{140,200},scroll,190,1.f/60);
        assert(scroll==190);
        g.Advance({140,200},chosen,longGrid,false,scroll);
        assert((chosen==Selection{1,2,3,4})&&g.Rect().t==35);
        const auto clip=g.VisibleRect();assert(clip.t==view.t&&clip.b==view.b);
        float up=scroll;for(int i=0;i<60;++i)up=EdgeScroll(view,{140,20},up,190,1.f/60);
        assert(up==0);
        assert(EdgeScroll(view,{140,100},100,190,.016f)==100);
        assert(EdgeScroll(view,{1000,200},100,190,.016f)==100);
        assert(EdgeScroll(view,{140,200},185,190,5.f)==190);
        g.Advance({140,20},chosen,longGrid,false,0); // retract removes off-screen picks
        assert(!chosen.contains(3)&&!chosen.contains(4));
        g.Cancel(chosen);assert(chosen.empty()&&!g.active);
    }
    std::cout<<"Shelf measured labels, padding, exact-fit threshold, wrapping and document stack columns passed\n";
}
