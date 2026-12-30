#pragma once
#include <algorithm>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace sys {
struct ProcLeaders {
    std::wstring cpuName, ramName;
    double cpu = 0;
    uint64_t bytes = 0, at = 0;
    bool valid = false, baseline = false;
    bool Fresh(uint64_t now) const { return valid && at && at <= now && now - at <= 4000; }
};

namespace dashboard {
constexpr int Spotlight = 1, Attention = 2, Trends = 4;
constexpr int Extras(int saved) { return saved < 0 ? 0 : saved & (Spotlight | Attention | Trends); }

struct Group {
    std::wstring_view name;
    uint64_t dCpu, mem;
};

// Called once on the complete, case-insensitively merged list, before
// partial_sort. The first name in merge order wins ties in either metric.
inline ProcLeaders Leaders(const std::vector<Group>& groups, double capacity, uint64_t at) {
    ProcLeaders result;
    result.at = at;
    result.valid = true;
    result.baseline = capacity > 0;
    uint64_t peak = 0;
    for (const auto& group : groups) {
        if (result.baseline && group.dCpu > peak) {
            peak = group.dCpu;
            result.cpuName.assign(group.name);
        }
        if (group.mem > result.bytes) {
            result.bytes = group.mem;
            result.ramName.assign(group.name);
        }
    }
    if (peak) result.cpu = std::min(1., static_cast<double>(peak) / capacity);
    return result;
}

constexpr int Demand(int visible, bool open, bool current, bool covered, bool editing) {
    return open && current && !covered && !editing ? Extras(visible) : 0;
}
}
}
