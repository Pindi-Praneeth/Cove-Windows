#include "../src/now_media_layout.h"
#include <cassert>
#include <cstdio>
using namespace now_media;
int main(){
    unsigned checked=0;
    for(int w=100;w<=600;w+=5)for(int h=20;h<=230;++h)for(bool seek:{false,true})for(bool pin:{false,true}){
        const auto a=Arrange(static_cast<float>(w),static_cast<float>(h),seek,pin);
        const auto ready=Arrange(static_cast<float>(w),static_cast<float>(h),!seek,pin);
        assert(a.seekH==ready.seekH&&a.seekTop==ready.seekTop&&a.titleTop==ready.titleTop&&a.controlsTop==ready.controlsTop&&a.playX==ready.playX);
        assert(a.x>=0&&a.x+a.w<=w+.001f);
        assert(a.art>=0&&a.artTop>=0&&a.artTop+a.art<=h+.001f);
        assert(a.titleTop>=0&&a.titleTop+a.titleH<=h+.001f);
        if(a.artistH)assert(a.artistTop>=a.titleTop+a.titleH+1.f&&a.artistTop+a.artistH<=h+.001f);
        if(a.playSize){
            assert(a.controlsTop>=(a.artistH?a.artistTop+a.artistH:a.titleTop+a.titleH)+2.f);
            assert(a.controlsTop+a.playSize<=h+.001f);
            assert(a.prevX-a.sideSize*.5f>=a.x-.001f&&a.nextX+a.sideSize*.5f<=a.x+a.w+.001f);
            assert(a.prevX+a.sideSize*.5f<a.playX-a.playSize*.5f);
            assert(a.playX+a.playSize*.5f<a.nextX-a.sideSize*.5f);
        }
        if(a.seekH)assert(a.seekTop>=a.controlsTop+a.playSize+1.f&&a.seekTop+a.seekH<=h+.001f);
        if(a.pinSize){
            assert(a.pinX+a.pinSize*.5f<=w+.001f);
            assert(a.pinY-a.pinSize*.5f>=0&&a.pinY+a.pinSize*.5f<=h+.001f);
            if(a.playSize)assert(a.pinY+a.pinSize*.5f<=a.controlsTop);
            if(a.titleTop<a.pinY+a.pinSize*.5f&&a.titleTop+a.titleH>a.pinY-a.pinSize*.5f)
                assert(a.x+a.titleW<a.pinX-a.pinSize*.5f);
        }
        if(w>=180&&h>=90)assert(a.artistH&&a.playSize&&(!seek||a.seekH));
        ++checked;
    }
    std::printf("now media layout: %u compact/wide/animated cases PASS\n",checked);
}
