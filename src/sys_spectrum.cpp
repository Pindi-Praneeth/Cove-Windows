#include "spectrum.h"
#include "render_signal.h"
#include "audio_signal_policy.h"

#include <windows.h>
#include <audioclient.h>
#include <mmdeviceapi.h>
#include <mmreg.h>
#include <ks.h>
#include <ksmedia.h>
#include <wrl/client.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <complex>
#include <cstdint>
#include <mutex>
#include <thread>
#include <vector>

using Microsoft::WRL::ComPtr;

namespace sys {

namespace {

constexpr int kN = 2048; // fft size: ~43 ms at 48 kHz, enough resolution for the low bands
constexpr int kHop = 1024; // a new spectrum every 1024 samples, ~47 per second, plenty for eased light
constexpr REFERENCE_TIME kBuf = 600000; // 60 ms capture buffer: room for the slower look below
constexpr DWORD kLookMs = 30; // bars at 20-30 fps read no better for twice the wakeups
constexpr float kLoHz = 32, kHiHz = 16000;
constexpr float kFloorDb = -72, kTopDb = -12; // mapped to 0..1
constexpr float kPi = 3.14159265f;

bool IsFloat(const WAVEFORMATEX* f) {
    if (f->wFormatTag == WAVE_FORMAT_IEEE_FLOAT) return true;
    return f->wFormatTag == WAVE_FORMAT_EXTENSIBLE && f->cbSize>=sizeof(WAVEFORMATEXTENSIBLE)-sizeof(WAVEFORMATEX) && reinterpret_cast<const WAVEFORMATEXTENSIBLE*>(f)->SubFormat == KSDATAFORMAT_SUBTYPE_IEEE_FLOAT;
}

void Fft(std::vector<std::complex<float>>& a, const std::vector<std::complex<float>>& tw) { // in place, radix 2
    const int n = (int)a.size();
    for (int i = 1, j = 0; i < n; ++i) { // bit reversal
        int bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap(a[i], a[j]);
    }
    for (int len = 2; len <= n; len <<= 1) {
        int step = n / len;
        for (int i = 0; i < n; i += len)
            for (int k = 0; k < len / 2; ++k) {
                std::complex<float> u = a[i + k], v = a[i + k + len / 2] * tw[k * step];
                a[i + k] = u + v;
                a[i + k + len / 2] = u - v;
            }
    }
}

}

struct Spectrum::Impl {
    std::thread worker;
    std::atomic<bool> stop{false};
    mutable std::mutex lock;
    float bands[kBands] = {};
    float packetPeak=0.f;
    bool packetSeen=false;

    std::vector<float> ring = std::vector<float>(kN), window = std::vector<float>(kN);
    std::vector<std::complex<float>> buf = std::vector<std::complex<float>>(kN), tw = std::vector<std::complex<float>>(kN / 2);
    int head = 0, fresh = 0;

    Impl() {
        for (int i = 0; i < kN; ++i) window[i] = 0.5f - 0.5f * std::cos(2 * kPi * i / (kN - 1)); // hann
        for (int k = 0; k < kN / 2; ++k) tw[k] = std::polar(1.0f, -2 * kPi * k / kN);
        worker = std::thread([this] { Run(); });
    }

    ~Impl() {
        stop = true;
        if (worker.joinable()) worker.join();
    }

    void Push(float v, float rate) {
        ring[head] = v;
        head = (head + 1) % kN;
        if (++fresh >= kHop) {
            fresh = 0;
            Analyze(rate);
        }
    }

    void Analyze(float rate) {
        for (int i = 0; i < kN; ++i) buf[i] = {ring[(head + i) % kN] * window[i], 0};
        Fft(buf, tw);
        float out[kBands];
        float binHz = rate / kN, norm = 4.0f / kN; // hann halves amplitude, one-sided doubles it
        for (int b = 0; b < kBands; ++b) { // log spaced bands, peak bin inside each
            float f0 = kLoHz * std::pow(kHiHz / kLoHz, (float)b / kBands), f1 = kLoHz * std::pow(kHiHz / kLoHz, (float)(b + 1) / kBands);
            int i0 = (std::clamp)((int)(f0 / binHz),1,kN/2-1), i1 = (std::max)(i0, (std::min)(kN / 2 - 1, (int)(f1 / binHz)));
            float peak = 0;
            for (int i = i0; i <= i1; ++i) peak = (std::max)(peak, std::abs(buf[i]));
            float db = 20 * std::log10(peak * norm + 1e-9f) + 6.0f * b / kBands; // gentle tilt, highs carry less energy
            out[b] = std::clamp((db - kFloorDb) / (kTopDb - kFloorDb), 0.0f, 1.0f);
        }
        std::lock_guard<std::mutex> g(lock);
        std::copy(out, out + kBands, bands);
    }

    void Silence() {
        std::lock_guard<std::mutex> g(lock);
        std::fill(bands,bands+kBands,0.f);packetPeak=0.f;packetSeen=false;
    }

    bool Capture() { // signal from the currently audible render endpoint; not a per-app capture
        ComPtr<IMMDeviceEnumerator> en;
        ComPtr<IMMDevice> dev;
        ComPtr<IAudioClient> client;
        ComPtr<IAudioCaptureClient> cap;
        WAVEFORMATEX* fmt = nullptr;
        if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&en))) ||
            FAILED(en->GetDefaultAudioEndpoint(eRender,eMultimedia,&dev)))return false;
        auto endpoints=signal::Active(en.Get());
        std::wstring selected=signal::Id(dev.Get());
        float level=0.f;
        for(const auto& e:endpoints)if(e.id==selected)level=signal::Peak(e);
        for(const auto& e:endpoints){
            const float peak=signal::Peak(e);
            if(audio_signal::SwitchOutput(level,peak)){dev=e.device;selected=e.id;level=peak;}
        }
        if(FAILED(dev->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, (void**)client.GetAddressOf())) || FAILED(client->GetMixFormat(&fmt)))
            return false;
        if(!fmt)return false;
        bool isFloat = IsFloat(fmt);
        const bool pcm=fmt->wFormatTag==WAVE_FORMAT_PCM||(fmt->wFormatTag==WAVE_FORMAT_EXTENSIBLE&&fmt->cbSize>=sizeof(WAVEFORMATEXTENSIBLE)-sizeof(WAVEFORMATEX)&&reinterpret_cast<const WAVEFORMATEXTENSIBLE*>(fmt)->SubFormat==KSDATAFORMAT_SUBTYPE_PCM);
        int ch = fmt->nChannels, bits = fmt->wBitsPerSample;
        float rate = (float)fmt->nSamplesPerSec;
        const size_t stride=fmt->nBlockAlign;
        bool ok=(pcm||isFloat)&&ch>0&&rate>0&&audio_signal::Supported(isFloat,static_cast<unsigned>(bits))&&stride>=static_cast<size_t>(ch)*(static_cast<size_t>(bits)/8u);
        ok = ok && SUCCEEDED(client->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_LOOPBACK, kBuf, 0, fmt, nullptr)) &&
             SUCCEEDED(client->GetService(IID_PPV_ARGS(&cap))) && SUCCEEDED(client->Start());
        CoTaskMemFree(fmt);
        if (!ok) return false;
        ULONGLONG quiet=GetTickCount64(),routeAt=quiet;
        std::fill(ring.begin(),ring.end(),0.f);head=fresh=0;Silence();
        while (!stop) {
            Sleep(kLookMs); // polled: loopback events are unreliable when nothing plays
            const auto now=GetTickCount64();
            if(now-routeAt>=1500){
                routeAt=now;
                endpoints=signal::Active(en.Get());
                float current=0.f;
                bool switched=false;
                for(const auto& e:endpoints)if(e.id==selected)current=signal::Peak(e);
                for(const auto& e:endpoints)if(e.id!=selected&&audio_signal::SwitchOutput(current,signal::Peak(e))){switched=true;break;}
                if(switched)break; // reopen on the currently audible render endpoint
            }
            UINT32 packet = 0;
            if (FAILED(cap->GetNextPacketSize(&packet))) break; // device changed or vanished, reopen the new default
            if (packet == 0 && GetTickCount64() - quiet > 120) { // nothing playing: no packets arrive at all
                Silence();
                quiet = GetTickCount64();
            }
            while (packet > 0 && !stop) {
                BYTE* data = nullptr;
                UINT32 frames = 0;
                DWORD flags = 0;
                if (FAILED(cap->GetBuffer(&data, &frames, &flags, nullptr, nullptr))) return true;
                bool silent = (flags & AUDCLNT_BUFFERFLAGS_SILENT) != 0;
                const size_t sampleBytes=static_cast<size_t>(bits)/8u;
                int lane=0;
                float strongest=0.f;
                if(!silent&&data){
                    // Select the strongest actual channel per packet; summing
                    // phase-opposed stereo can erase an otherwise audible signal.
                    for(int c=0;c<ch;++c){
                        float energy=0.f;
                        for(UINT32 f=0;f<frames;++f){
                            const float v=audio_signal::Sample(data+static_cast<size_t>(f)*stride+static_cast<size_t>(c)*sampleBytes,static_cast<unsigned>(bits),isFloat);
                            energy+=v*v;
                        }
                        if(energy>strongest){strongest=energy;lane=c;}
                    }
                }
                float peak=0.f;
                for(UINT32 f=0;f<frames;++f){
                    const float value=silent||!data?0.f:audio_signal::Sample(data+static_cast<size_t>(f)*stride+static_cast<size_t>(lane)*sampleBytes,static_cast<unsigned>(bits),isFloat);
                    peak=(std::max)(peak,std::fabs(value));
                    Push(value,rate);
                }
                {std::lock_guard<std::mutex> g(lock);packetPeak=peak;packetSeen=true;}
                cap->ReleaseBuffer(frames);
                quiet = GetTickCount64();
                if (FAILED(cap->GetNextPacketSize(&packet))) return true;
            }
        }
        client->Stop();
        return true;
    }

    void Run() {
        HRESULT co = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        while (!stop) {
            if (!Capture()) Silence();
            for (int i = 0; i < 25 && !stop; ++i) Sleep(20); // brief pause before reopening
        }
        if (SUCCEEDED(co)) CoUninitialize();
    }
};

Spectrum::Spectrum() : impl(std::make_unique<Impl>()) {}
Spectrum::~Spectrum() = default;

bool Spectrum::ReadPeak(float& peak) const {
    std::lock_guard<std::mutex> g(impl->lock);peak=impl->packetPeak;return impl->packetSeen;
}

void Spectrum::Read(float (&bands)[kBands]) const {
    std::lock_guard<std::mutex> g(impl->lock);
    std::copy(impl->bands, impl->bands + kBands, bands);
}

}
