#include "../src/find_results_layout.h"
#include <cassert>
#include <cstdio>

int main(){
    using cove::FindResultsLayout;
    for(int count:{1,2,6,13,42,100})for(int cols:{1,2})for(float height:{24.f,49.f,97.f,150.f,234.f,400.f}){
        const FindResultsLayout layout{count,cols,height};
        for(int i=0;i<count;++i){
            float offset=layout.Reveal(0,i);
            const auto range=layout.Visible(offset);
            assert(range.first<=i&&i<range.end);
            assert(offset>=0&&offset<=layout.MaxScroll());
        }
        for(int i=0;i<=10;++i){
            const float offset=layout.MaxScroll()*static_cast<float>(i)/10.f;
            const auto range=layout.Visible(offset);
            const int first=layout.SelectionInView(0,offset),last=layout.SelectionInView(count-1,offset);
            assert(range.first<=first&&first<range.end);
            assert(range.first<=last&&last<range.end);
            assert(first<=last);
        }
        assert(layout.Visible(layout.MaxScroll()).end==count);
    }
    const std::vector<int> shown{10,20,30,40},removed{10,30,40},reordered{40,30,20,10};
    assert(cove::ResolveFindCommand(shown,removed,1)==-1); // never execute row 1's replacement
    assert(cove::ResolveFindCommand(shown,removed,2)==1);
    assert(cove::ResolveFindCommand(shown,reordered,1)==2);
    assert(cove::ResolveFindCommand(shown,reordered,1,true)==-1);
    assert(cove::ResolveFindCommand(shown,{},0)==-1);
    assert(cove::ResolveFindCommand({},removed,1)==1);
    puts("Find results: continuous range, reveal, manual selection, last row and stable command identity passed");
}
