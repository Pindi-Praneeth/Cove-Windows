#include "../src/calendar_layout.h"
#include <cassert>
#include <cstdio>
int main(){
    using namespace cove;
    for(int w=180;w<=900;++w)for(int h=180;h<=900;h+=12){
        const auto f=LayoutCalendarFooter(float(w),float(h));
        assert(f.dateY>=h-CalendarFooterHeight);
        assert(f.dateY+20<=f.actionY);
        assert(f.actionY+24<=h);
        assert(f.refreshW>0&&f.actionX>=f.refreshW+8);
        assert(f.actionX+f.actionW<=w);
    }
    for(int row=12;row<=100;++row)for(int col=20;col<=160;++col){
        auto d=CalendarDay(float(row),float(col));
        assert(d.textShift<=0&&d.markerOffset>0&&d.markerRadius>0);
        assert(d.markerOffset+d.markerRadius<=float(row)*.43f);
        assert(d.markerOffset+d.markerRadius<=float(col)*.43f);
        assert(d.textSize>=8&&d.textSize<=13.5f);
        assert(d.markerOffset-d.markerRadius>d.textShift);
    }
    assert(CalendarDay(28,40).markerRadius>=2.49f);
    puts("Calendar footer controls and day indicator geometry verified across responsive layouts.");
}
