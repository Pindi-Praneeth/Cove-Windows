#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
namespace audio_signal {
inline bool Supported(bool floating,unsigned bits){return floating?bits==32:bits==16||bits==24||bits==32;}
inline float Sample(const std::uint8_t* data,unsigned bits,bool floating){
    if(floating&&bits==32){
        float v=0.f;std::memcpy(&v,data,sizeof(v));
        return std::isfinite(v)?std::clamp(v,-1.f,1.f):0.f;
    }
    if(floating)return 0.f;
    if(bits==16){std::int16_t v=0;std::memcpy(&v,data,sizeof(v));return static_cast<float>(v)/32768.f;}
    if(bits==24){
        std::int32_t v=static_cast<std::int32_t>(data[0])|(static_cast<std::int32_t>(data[1])<<8)|(static_cast<std::int32_t>(data[2])<<16);
        if((v&0x800000)!=0)v-=0x1000000;
        return static_cast<float>(v)/8388608.f;
    }
    if(bits==32){std::int32_t v=0;std::memcpy(&v,data,sizeof(v));return static_cast<float>(v)/2147483648.f;}
    return 0.f;
}
inline bool SwitchOutput(float current,float candidate){return candidate>.003f&&candidate>current*1.5f+.002f;}
}
