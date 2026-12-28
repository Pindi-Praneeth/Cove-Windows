#include "audio_signal_policy.h"
#include <cassert>
#include <cstdio>
#include <limits>
int main(){
    using namespace audio_signal;
    const std::uint8_t a[]={0,0x80},b[]={0,0,0x80},c[]={0,0,0,0x80};
    assert(Supported(false,16)&&Supported(false,24)&&Supported(false,32)&&Supported(true,32));
    assert(!Supported(true,16)&&!Supported(false,8));
    assert(Sample(a,16,false)==-1.f&&Sample(b,24,false)==-1.f&&Sample(c,32,false)==-1.f);
    const std::uint8_t positive[]={0,0,0x40,0};assert(Sample(positive,24,false)==.5f);
    float f=.375f;assert(Sample(reinterpret_cast<const std::uint8_t*>(&f),32,true)==f);
    f=std::numeric_limits<float>::quiet_NaN();assert(Sample(reinterpret_cast<const std::uint8_t*>(&f),32,true)==0.f);
    assert(SwitchOutput(0.f,.05f)&&!SwitchOutput(.1f,.13f)&&!SwitchOutput(0.f,.001f));
    std::puts("audio signal: real 16/24/32-bit PCM, float validation and endpoint switching passed");
}
