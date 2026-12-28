#include "../src/bt_orbit_layout.h"
#include "../src/device_sheet_layout.h"
#include <cassert>
#include <cstdio>

using namespace cove;
static void Check(float w,float h,std::size_t connected,std::size_t other){
    const auto l=LayoutBtOrbit(w,h,connected,other);
    assert(l.width==w&&l.height>=h&&l.coreR>0.f);
    assert(l.coreX==w*.5f&&l.coreY==l.height*.5f);
    assert(l.nodes.size()==connected+other);
    std::vector<bool> seenIn(connected),seenOut(other);
    bool outer=false;float rx=0,ry=0;
    for(const auto& ring:l.rings){
        assert(ring.rx>rx&&ring.ry>ry&&ring.rx<=w*.5f&&ring.ry<=l.height*.5f);
        if(!ring.inner)outer=true;else assert(!outer);
        rx=ring.rx;ry=ring.ry;
    }
    for(std::size_t i=0;i<l.nodes.size();++i){
        const auto& a=l.nodes[i];
        assert(a.r>=10.f&&a.HitRadius()>=16.f);
        assert(a.x-a.HitRadius()>=0.f&&a.x+a.HitRadius()<=w);
        assert(a.Top()>=0.f&&a.Bottom()<=l.height);
        assert(a.ring<l.rings.size());const auto& ring=l.rings[a.ring];
        assert(a.inner==ring.inner);
        const float x=(a.x-l.coreX)/ring.rx,y=(a.y-l.coreY)/ring.ry;
        assert(std::fabs(x*x+y*y-1.f)<.002f);
        assert(btmap::Clear(a.x,a.y,a.HitRadius(),l.coreX,l.coreY,l.coreR));
        if(a.inner){assert(a.index<connected&&!seenIn[a.index]);seenIn[a.index]=true;}
        else{assert(a.index<other&&!seenOut[a.index]);seenOut[a.index]=true;}
        for(std::size_t j=0;j<i;++j){const auto& b=l.nodes[j];assert(btmap::Clear(a.x,a.y,a.HitRadius(),b.x,b.y,b.HitRadius()));}
    }
    for(bool b:seenIn)assert(b);
    for(bool b:seenOut)assert(b);
    const auto reordered=LayoutBtOrbit(w,h,connected,other);
    assert(reordered.height==l.height&&reordered.rings.size()==l.rings.size());
    for(std::size_t i=0;i<l.nodes.size();++i){assert(reordered.nodes[i].x==l.nodes[i].x&&reordered.nodes[i].y==l.nodes[i].y);}
}
static void CheckSheets(){
    assert(BtListButton(90,118,100,200)==BtListButtonVisibility::Partial);
    assert(BtListButton(185,213,100,200)==BtListButtonVisibility::Partial);
    assert(BtListButton(110,138,100,200)==BtListButtonVisibility::Full);
    assert(BtListButton(70,98,100,200)==BtListButtonVisibility::Hidden);
    assert(WifiTrayHeight(620.f)==540.f&&WifiTrayHeight(360.f)==360.f);
    assert(BtTrayHeight(620.f)==540.f&&BtTrayHeight(360.f)==360.f);
    for(float w:{200.f,280.f,354.f,355.f,360.f,660.f})for(bool paired:{false,true}){
        const float h=BtDetailHeight(w);
        auto d=LayoutBtDetail(w,h,paired);
        assert(d.action.y+d.action.h<=h-8.f&&d.action.h==28.f);
        assert(d.name.y+d.name.h<=h&&d.status.y+d.status.h<=h);
        assert(!DeviceRectsOverlap(d.name,d.status));
        assert(!DeviceRectsOverlap(d.name,d.action,6.f));
        assert(!DeviceRectsOverlap(d.status,d.action,6.f));
        if(paired)assert(!DeviceRectsOverlap(d.action,d.forget,8.f)&&d.forget.y>=0.f&&d.forget.y+d.forget.h<=h);
    }
    // Physical report: 1 connected, 10 paired on a wide drawer. Free the
    // oversized inspection footer; keep all 11 devices fully in the viewport.
    for(float w:{600.f,626.f,660.f}){
        const float bodyH=320.f;
        const float viewport=bodyH-BtDetailHeight(w)-7.f;
        auto map=LayoutBtOrbit(w-14.f,viewport,1,10);
        assert(map.height<=viewport&&map.nodes.size()==11);
        Check(w-14.f,viewport,1,10);
    }
    for(float w:{425.f,500.f,660.f}){
        const auto compact=LayoutWifiSheet(w,440.f),roomy=LayoutWifiSheet(w,WifiTrayHeight(620.f));
        assert(roomy.body.h>=compact.body.h+99.f&&roomy.mapRoom);
        assert(!DeviceRectsOverlap(roomy.body,roomy.name)&&!DeviceRectsOverlap(roomy.body,roomy.details));
    }
    const auto fits=[](DeviceRect r,float w,float h){return r.x>=0&&r.y>=0&&r.w>=0&&r.h>=0&&r.x+r.w<=w&&r.y+r.h<=h;};
    for(float w:{220.f,250.f,285.f,360.f,444.f,445.f,500.f,660.f})for(float h:{260.f,340.f,500.f,720.f}){
        auto b=LayoutBtSheet(w,h);
        const DeviceRect bSwitch{b.switchX-20,b.headerY-11,40,22},bSettings{b.settingsX-15,b.headerY-15,30,30},bClose{b.closeX-15,b.headerY-15,30,30};
        const DeviceRect bt[]={b.title,b.summary,b.devices,b.shared,b.mode,b.action,b.body,bSwitch,bSettings,bClose};
        for(std::size_t i=0;i<sizeof(bt)/sizeof(bt[0]);++i){assert(fits(bt[i],w,h));for(std::size_t j=0;j<i;++j)assert(!DeviceRectsOverlap(bt[i],bt[j]));}
        assert(b.body.w==w-24.f&&b.action.w<=150.f);
        for(bool joining:{false,true}){
        auto n=LayoutWifiSheet(w,h,joining);
        const DeviceRect wSwitch{n.switchX-20,n.headerY-11,40,22},wSettings{n.settingsX-15,n.headerY-15,30,30},wClose{n.closeX-15,n.headerY-15,30,30};
        const DeviceRect wifi[]={n.title,n.summary,n.mode,n.scan,n.body,n.label,n.name,n.details,n.disconnect,n.forget,wSwitch,wSettings,wClose};
        for(std::size_t i=0;i<sizeof(wifi)/sizeof(wifi[0]);++i){assert(fits(wifi[i],w,h));for(std::size_t j=0;j<i;++j)assert(!DeviceRectsOverlap(wifi[i],wifi[j]));}
        assert(n.name.w==n.details.w&&n.name.w>=(std::min)(w-24.f,192.f));
        assert(n.mapRoom==(n.body.w>=220.f&&n.body.h>=100.f));
        if(w>=500.f&&!joining){assert(n.body.y==60.f);assert(n.body.h>=h-140.f);}
        if(joining)assert(n.footer.h>=100.f);
        }
    }
}
int main(){
    CheckSheets();
    // Test the complete circular trajectory, not only the initial layout.
    // Each badge retains its own ring and index, with rectangular hit bounds
    // safe at all sampled phases (the constructor also has an analytic bound).
    for(const auto& dims: {std::array<float,2>{220,250},{360,260},{500,400}}){
        const auto moving=LayoutBtOrbit(dims[0],dims[1],2,2);
        assert(moving.rotating&&moving.rings.size()==2);
        for(int i=0;i<360;++i){
            const float a=2.f*btmap::pi*static_cast<float>(i)/360.f;
            std::vector<BtOrbitNode> seen;
            for(const auto& base:moving.nodes){
                auto n=OrbitAt(moving,base,a);const auto& r=moving.rings[n.ring];
                assert(n.inner==r.inner&&n.index==base.index&&n.ring==base.ring);
                assert(n.x-n.HitRadius()>=0&&n.x+n.HitRadius()<=moving.width);
                assert(n.Top()>=0&&n.Bottom()<=moving.height);
                const float x=(n.x-moving.coreX)/r.rx,y=(n.y-moving.coreY)/r.ry;
                assert(std::fabs(x*x+y*y-1.f)<.002f);
                assert(btmap::Clear(n.x,n.y,n.HitRadius(),moving.coreX,moving.coreY,moving.coreR));
                for(const auto& p:seen)assert(btmap::Clear(n.x,n.y,n.HitRadius(),p.x,p.y,p.HitRadius()));
                seen.push_back(n);
            }
        }
    }
    auto denseStatic=LayoutBtOrbit(250,180,4,36);
    assert(!denseStatic.rotating&&denseStatic.nodes.size()==40);
    auto p=OrbitAt(denseStatic,denseStatic.nodes.front(),2.f);
    assert(p.x==denseStatic.nodes.front().x&&p.y==denseStatic.nodes.front().y);
    for(float w:{100.f,160.f,220.f,285.f,360.f,500.f})
        for(float h:{85.f,160.f,250.f,400.f})
            for(std::size_t total:{0,1,4,12,30,100})
                for(std::size_t inner:{std::size_t{0},total/2,total})Check(w,h,inner,total-inner);
    // Typical wide and narrow cases should both fit a real viewport with four
    // devices; maps never use a repeated hub even when resorting to scrolling.
    assert(LayoutBtOrbit(360,260,2,2).height==260);
    assert(LayoutBtOrbit(220,250,1,3).height==250);
    // 30 devices should use the adaptive map rather than its tall fallback at
    // desktop size. Device-name lengths do not enter geometry calculations.
    const auto dense=LayoutBtOrbit(500,300,4,26);
    assert(dense.height<=600&&dense.rings.size()<=5);
    const auto longNames=LayoutBtOrbit(180,150,1,29);
    assert(longNames.nodes.size()==30); // detail wrapping never changes map
    puts("Bluetooth orbit: single hub, all nodes, concentric guides, bounded hit boxes, deterministic layout passed");
}
