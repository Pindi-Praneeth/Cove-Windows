#pragma once

// Canonical native compact-control tokens. Motion rates retain the proven
// per-role values; geometry is for compact action surfaces, not cards or rails.
// No state, allocation, timer, dependency or imported component implementation.
namespace cove::control_component {
inline constexpr float kRadius = 8.f;
inline constexpr float kHoverEase = 16.f;
inline constexpr float kPressEase = 26.f;
inline constexpr float kCardHoverEase = 14.f;

constexpr float Radius(float height) {
    return height * .5f < kRadius ? height * .5f : kRadius;
}
}