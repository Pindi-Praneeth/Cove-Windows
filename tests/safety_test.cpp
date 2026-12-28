#include "safety.h"
#include <cassert>
#include <limits>
#include <vector>

int main() {
    assert(!safety::EditReady(0, 0, 0));
    assert(!safety::EditReady(5, 0, 0));
    assert(!safety::EditReady(std::numeric_limits<double>::infinity(), 0, 1));
    assert(safety::EditReady(0.25, 0, 1));
    assert(safety::Trim(true, 0.1, 0, 0.25, 0.25) == 0);
    assert(safety::Trim(false, 0.1, 0, 0.25, 0.25) == 0.25);
    assert(safety::Trim(true, 4, 0, 4, 4) == 3);
    assert(safety::Trim(false, 0, 2, 4, 4) == 3);
    for (size_t channels : {1u, 2u, 8u}) {
        for (size_t count = 1; count <= 32; ++count) {
            std::vector<float> src(count * channels), dst(channels);
            for (size_t i = 0; i < src.size(); ++i) src[i] = float(i);
            for (double ratio : {0.997, 1.0, 1.003}) {
                for (double p = 0; p < double(count); p += ratio) {
                    safety::Frame(dst.data(), src.data(), count, channels, p);
                    for (size_t c = 0; c < channels; ++c)
                        assert(std::abs(dst[c] - ((std::min)(p, double(count - 1)) * double(channels) + double(c))) < 0.0001);
                }
            }
        }
    }
    const std::wstring base = L"https://provider.test/items";
    for (std::wstring invalid : {L"", L"//other.test/", L"http://provider.test/", L"https://other.test/",
            L"https://provider.test:444/", L"https://provider.test.evil.test/", L"https://user@provider.test/",
            L"/\\invalid", L"/line\nbreak"}) assert(!safety::NextPage(base, invalid));
    std::wstring next = L"/next?q=1";
    assert(safety::NextPage(base, next) && next == L"https://provider.test/next?q=1");
    assert(safety::NextPage(base, next));
    int n = 0;
    assert(safety::CaptureName(L"Recording", L".mp4", 999, [&](const auto&) { ++n; return true; }).empty() && n == 999);
    assert(safety::CaptureName(L"Recording", L".mp4", 2, [](const auto& p) { return p == L"Recording.mp4"; }) == L"Recording (2).mp4");
}
