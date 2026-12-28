#pragma once
#include <windows.h>
#include <endpointvolume.h>
#include <mmdeviceapi.h>
#include <wrl/client.h>
#include <vector>
#include <string>
#include <algorithm>

namespace sys::signal {
using Microsoft::WRL::ComPtr;
struct Endpoint {
    ComPtr<IMMDevice> device;
    ComPtr<IAudioMeterInformation> meter;
    std::wstring id;
    UINT channels=0;
};
inline std::vector<Endpoint> Active(IMMDeviceEnumerator* en) {
    std::vector<Endpoint> out;
    ComPtr<IMMDeviceCollection> list;
    if(!en||FAILED(en->EnumAudioEndpoints(eRender,DEVICE_STATE_ACTIVE,&list)))return out;
    UINT count=0;
    if(FAILED(list->GetCount(&count)))return out;
    for(UINT i=0;i<count;++i){
        Endpoint e;
        if(FAILED(list->Item(i,&e.device))||
           FAILED(e.device->Activate(__uuidof(IAudioMeterInformation),CLSCTX_ALL,nullptr,
                 reinterpret_cast<void**>(e.meter.GetAddressOf()))))continue;
        LPWSTR raw=nullptr;
        if(SUCCEEDED(e.device->GetId(&raw))&&raw)e.id=raw;
        CoTaskMemFree(raw);
        if(e.id.empty())continue;
        e.meter->GetMeteringChannelCount(&e.channels);
        out.push_back(std::move(e));
    }
    return out;
}
inline float Peak(const Endpoint& e) {
    float peak=0.f;
    return SUCCEEDED(e.meter->GetPeakValue(&peak))?std::clamp(peak,0.f,1.f):0.f;
}
inline std::wstring Id(IMMDevice* dev) {
    LPWSTR raw=nullptr;std::wstring id;
    if(dev&&SUCCEEDED(dev->GetId(&raw))&&raw)id=raw;
    CoTaskMemFree(raw);return id;
}
}
