#pragma once

namespace cove::idle_render {
// Decide only after committing the current frame, including the clear frame
// at the end of retraction. The compact pill's compositor is independent.
constexpr bool DrawerContinues(bool visible, bool fast, bool ambient, bool awake) {
    return visible && (fast || (ambient && awake));
}
constexpr bool RetryDrawerDevice(bool visible) { return visible; }
constexpr bool TypingContinues(bool recentKey,bool steadyCaret) { return recentKey&&!steadyCaret; }
}
