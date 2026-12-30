#pragma once
#include <cstddef>

namespace cove::find_art::size {
constexpr int kMaxPx=64;
constexpr int kMaxEntries=32;
constexpr int Normalize(int requested) { return requested<=32?32:requested<=48?48:64; }
// Use the actual render-target DPI, including Cove's zoom, not system DPI.
// 32/48/64 source pixels retain comfortable sampling headroom for 22-DIP rows.
constexpr int Bucket(float dpi) { return !(dpi>96.f)?32:dpi<=144.f?48:64; }
constexpr size_t Pixels(int px) { return size_t(Normalize(px))*Normalize(px); }
constexpr size_t Bytes(int px) { return Pixels(px)*4; }
constexpr size_t kMaxCacheBytes=kMaxEntries*Bytes(kMaxPx);
constexpr bool Full(size_t entries) { return entries>=kMaxEntries; }
}
