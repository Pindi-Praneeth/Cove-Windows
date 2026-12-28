#pragma once
#include <cstdint>

namespace sys::weather_request {
// All calls are serialized by the service's data lock.
enum class Mode { Off, Manual, Automatic };
struct Ticket {
    std::uint64_t generation;
    Mode mode;
};
class Policy {
    bool manual_ = false, automatic_ = false;
    std::uint64_t generation_ = 0;
public:
    Mode ModeNow() const {
        return manual_ ? Mode::Manual : automatic_ ? Mode::Automatic : Mode::Off;
    }
    void CityChanged(bool manual) { manual_ = manual; ++generation_; }
    bool AutomaticAllowed(bool allowed) {
        const Mode before = ModeNow();
        automatic_ = allowed;
        if (before == ModeNow()) return false;
        ++generation_;
        return true;
    }
    Ticket Snapshot() const { return {generation_, ModeNow()}; }
    bool Current(Ticket t) const {
        return t.mode != Mode::Off && t.mode == ModeNow() && t.generation == generation_;
    }
};
}
