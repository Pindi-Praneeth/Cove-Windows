#include "../src/find_results_layout.h"
#include "../src/find_edit.h"
#include <cassert>
#include <cstdio>

int main(){
    cove::FindEdit edit;
    std::wstring line=L"ab cd";
    edit.Move(line,false,false,false);
    assert(edit.caret==4&&edit.Type(line,L'X',120)&&line==L"ab cXd");
    edit.Move(line,false,true,true);
    assert(edit.Start()==3&&edit.Length()==2);
    assert(edit.Paste(line,L"Z\nignored",120)&&line==L"ab Zd"&&edit.caret==4);
    edit.Move(line,false,false,true);assert(edit.caret==3);
    edit.Move(line,false,false,true);assert(edit.caret==0);
    edit.Move(line,true,false,true);assert(edit.caret==3);
    edit.Set(line,line.size(),true);assert(edit.Length()==2);
    edit.Move(line,false,false,false);assert(edit.caret==3&&edit.Length()==0);
    assert(edit.Erase(line,true,true)&&line==L"ab ");
    edit.All(line);assert(!edit.Paste(line,L"\n",120)&&edit.Length()==3);
    assert(edit.Type(line,L'a',120)&&line==L"a");
    assert(!edit.Type(line,0xd83d,3)&&edit.Type(line,0xde00,3));
    assert(line.size()==3&&edit.caret==3);
    edit.Move(line,false,false,false);assert(edit.caret==1);
    edit.Move(line,true,true,false);assert(edit.Length()==2);
    assert(edit.Erase(line,false)&&line==L"a"&&edit.caret==1);
    const wchar_t pair[]={0xd83d,0xde00,0};
    assert(!edit.Paste(line,pair,2)&&line==L"a");
    assert(!edit.Type(line,0xde00,120));
    assert(edit.Erase(line,false)&&line.empty()&&!edit.Erase(line,true));
    assert(edit.Paste(line,L"  alpha\t beta\r\nmore",120)&&line==L"  alpha beta");
    assert(edit.Erase(line,false,true)&&line==L"  alpha ");
    edit.Set(line,0);edit.Set(line,4,true);
    assert(!edit.Insert(line,L"  al",120)&&edit.caret==4&&!edit.Length());
    using cove::FindResultsLayout;
    using cove::FindWheelRoute;
    assert(cove::RouteFindWheel(false,false,true)==FindWheelRoute::Ordinary);
    assert(cove::RouteFindWheel(true,false,true)==FindWheelRoute::Scroll);
    assert(cove::RouteFindWheel(true,true,true)==FindWheelRoute::Ignore);
    assert(cove::RouteFindWheel(true,false,false)==FindWheelRoute::Ignore);
    assert(cove::FindInteractionProtected(true,false,false,100,0));
    assert(cove::FindInteractionProtected(false,true,false,100,0));
    assert(cove::FindInteractionProtected(false,false,true,100,101));
    assert(!cove::FindInteractionProtected(false,false,false,100,101));
    assert(!cove::FindInteractionProtected(false,false,true,101,101));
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
