#pragma once
#include <cstdint>
#include <optional>

namespace sys::radio_policy {
// Called only under RadioState::mu. A single reconciler handles the latest
// visibility demand; requests made during an async lookup are not lost.
struct Plan { bool active; uint64_t epoch; };
class Demand {
public:
    bool Set(bool active) noexcept {
        if(closed_ || active_==active) return false;
        active_=active; ++epoch_; return Request();
    }
    bool Request() noexcept {
        if(closed_) return false;
        pending_=true;
        if(running_) return false;
        running_=true; return true;
    }
    std::optional<Plan> Take() noexcept {
        if(closed_ || !pending_) {running_=false;return std::nullopt;}
        pending_=false; return Plan{active_,epoch_};
    }
    bool Accept(Plan p) const noexcept {return !closed_ && p.epoch==epoch_ && p.active==active_;}
    bool AcceptEvent(uint64_t epoch) const noexcept {return !closed_ && active_ && epoch==epoch_;}
    bool Active() const noexcept {return !closed_ && active_;}
    bool Closed() const noexcept {return closed_;}
    void Failed() noexcept {running_=false;pending_=false;}
    void Close() noexcept {closed_=true;pending_=false;++epoch_;}
private:
    bool active_=false, pending_=false, running_=false, closed_=false;
    uint64_t epoch_=0;
};
}
