#pragma once
#include <cstddef>

namespace cove::shelfgrid {
struct ItemRange { size_t first, end; };

// Fixed-height rows: locate the exact same visible interval as a full scan.
// Binary search preserves inclusive edge checks and floating-point geometry.
// Selection still uses the full content-coordinate layout independently.
inline ItemRange VisibleItems(size_t count, size_t columns, float firstTop,
                              float height, float gap, float clipTop, float clipBottom) {
    if (!count || !columns) return {0, 0};
    const size_t rows = (count - 1) / columns + 1;
    const float pitch = height + gap;
    auto top = [&](size_t row) { return firstTop + static_cast<float>(row) * pitch; };
    auto lower = [&](auto before) {
        size_t lo = 0, hi = rows;
        while (lo < hi) {
            const size_t mid = lo + (hi - lo) / 2;
            if (before(mid)) lo = mid + 1;
            else hi = mid;
        }
        return lo;
    };
    const size_t first = lower([&](size_t row) { return top(row) + height < clipTop; });
    const size_t end = lower([&](size_t row) { return top(row) <= clipBottom; });
    auto item = [&](size_t row) { return row == rows ? count : row * columns; };
    return {item(first), item(end)};
}
}
