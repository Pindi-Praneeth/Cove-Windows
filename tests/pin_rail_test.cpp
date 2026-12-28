#include "../src/pin_rail.h"
#include "../src/pin_placement.h"
#include <cassert>
#include <cmath>
#include <limits>

using namespace cove;
int main() {
    assert(cove::PinMediaRailProgress(true,false,.85f)==0.f);
    assert(cove::PinMediaRailProgress(true,true,.85f)==.85f);
    assert(cove::PinMediaRailProgress(false,false,0.f)==-1.f);
    const PinPlacement saved{L"fixture-screen",PinFraction(-895,-1920,0,284),PinFraction(432,12,922,70)};
    const auto restored=PinPlacement::Decode(saved.Encode());
    assert(restored.monitor==saved.monitor && restored.x==saved.x && restored.y==5000);
    assert(PinCoordinate(restored.x,-1920,0,284)==-895);
    for(int dpi:{96,120,144,168,192,240}) {
        const int w=(284*dpi+48)/96, h=(70*dpi+48)/96, rail=(8*dpi+48)/96;
        const int y=PinCoordinate(restored.y,-720,180,h);
        assert(std::abs(2*(y+720)-(900-h))<=1);
        assert(PinCoordinate(0,30,1310,w)==30 && PinCoordinate(PinUnits,30,1310,w)==1310-w);
        assert(PinCoordinate(5000,-20,25,h)==-20 && PinFraction(200,-20,25,h)==0);
        const auto left=PinEdgeAt(1,-1920,-40,w,rail),right=PinEdgeAt(2,-1920,-40,w,rail);
        assert(left.shown==-1920 && left.hidden+w==-1920+rail);
        assert(right.shown+w==-40 && right.hidden==-40-rail);
        const int peek=60*dpi/96;
        assert(left.Preview(peek)==left.hidden+peek && left.Preview(peek)<left.shown);
        assert(right.Preview(peek)==right.hidden-peek && right.Preview(peek)>right.shown);
        for(int n=0;n<=PinUnits;n+=125) {
            const int at=PinCoordinate(n,-1920,-40,w);
            assert(at>=-1920 && at+w<=-40);
            assert(PinCoordinate(PinFraction(at,-1920,-40,w),-1920,-40,w)==at);
        }
    }
    for(const auto* bad:{L"",L"screen",L"x\t2\t-1",L"bad\t2\t10001",L"x\tz\t0",L"\t1\t2",L"x\t1\t2\t3"})
        assert(PinPlacement::Decode(bad).monitor.empty());
    assert(QuantizePinMeter(-1.f)==-1);
    assert(QuantizePinMeter(std::numeric_limits<float>::quiet_NaN())==-1);
    assert(QuantizePinMeter(std::numeric_limits<float>::infinity())==-1);
    assert(QuantizePinMeter(2.f)==128);
    for(int cpu=-1;cpu<=128;++cpu)for(int ram=-1;ram<=128;++ram) {
        const auto dual=BuildPinRail(70,true,cpu,ram);
        const auto& upper=dual.segments[0];
        const auto& lower=dual.segments[1];
        assert(dual.count==2);
        assert(upper.top==3 && upper.height==30 && lower.top==37 && lower.height==30);
        assert(upper.fillHeight==30*PinMeterFraction(cpu));
        assert(lower.fillHeight==30*PinMeterFraction(ram));
        assert(upper.fillTop>=upper.top&&upper.fillTop+upper.fillHeight==33);
        assert(lower.fillTop>=lower.top&&lower.fillTop+lower.fillHeight==67);
        for(int dpi:{96,120,144,168,192}) {
            // A 4 DIP separator remains positive after physical-pixel rounding.
            assert(std::lround(lower.top*dpi/96.f)-std::lround((upper.top+upper.height)*dpi/96.f)>=4);
        }
        const auto single=BuildPinRail(70,false,cpu,ram);
        assert(single.count==1&&single.segments[0].top==3&&single.segments[0].height==64);
        assert(single.segments[0].fillHeight==64*PinMeterFraction(cpu));
    }
}
