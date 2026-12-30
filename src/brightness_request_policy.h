#pragma once
#include <cstdint>
#include <chrono>

namespace cove::brightness {
// A zero token is reserved for the unavailable-worker response. Real
// requests are never zero, including after integer wrap.
using Ticket=std::uintptr_t;
struct LatestRequest {
    constexpr Ticket Begin() {
        if (++newest==0) ++newest;
        return newest;
    }
    constexpr Ticket Current() const { return newest; }
    constexpr bool Accepts(Ticket ticket) const { return newest==ticket; }
private:
    Ticket newest=0;
};
constexpr bool ReplyMatches(Ticket expected, Ticket actual){return expected==actual;}

// The provider's settling window belongs to the last hardware write, not
// the request ticket. A newer read-only request must respect that deadline.
struct ConfirmationWindow {
    using Clock=std::chrono::steady_clock;
    constexpr void Wrote(Clock::time_point completed,Clock::duration quiet){until=completed+quiet;}
    constexpr Clock::time_point Deadline() const{return until;}
    constexpr bool Ready(Clock::time_point now) const{return now>=until;}
private:
    Clock::time_point until{};
};
}
