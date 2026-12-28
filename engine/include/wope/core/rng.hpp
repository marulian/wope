#pragma once

/**
 * @file rng.hpp
 * @brief Deterministic PCG32 PRNG suitable for rollback netcode and replay synchronization.
 */

#include <chrono>

#include "wope/core/types.hpp"

namespace wope {

class DeterministicRng {
public:
    explicit constexpr DeterministicRng(u64 seed = 0x853C49E6748FEA9BULL,
                                        u64 stream = 0xDA3E39CB94B95BDBULL) noexcept
        : state_(0ULL), inc_((stream << 1U) | 1ULL) {
        (void)next_u32();
        state_ += seed;
        (void)next_u32();
    }

    constexpr u32 next_u32() noexcept {
        const u64 old_state = state_;
        state_ = old_state * 6364136223846793005ULL + inc_;
        const u32 xorshifted = static_cast<u32>(((old_state >> 18U) ^ old_state) >> 27U);
        const u32 rot = static_cast<u32>(old_state >> 59U);
        return (xorshifted >> rot) | (xorshifted << ((0U - rot) & 31U));
    }

    constexpr u32 next_range(u32 bound) noexcept {
        if (bound == 0U) {
            return 0U;
        }
        const u32 threshold = (0U - bound) % bound;
        for (;;) {
            const u32 r = next_u32();
            if (r >= threshold) {
                return r % bound;
            }
        }
    }

    constexpr f32 next_unit_f32() noexcept {
        return static_cast<f32>(next_u32() >> 8U) * (1.0F / 16777216.0F);
    }

    [[nodiscard]] constexpr u64 raw_state() const noexcept { return state_; }
    [[nodiscard]] constexpr u64 raw_inc() const noexcept { return inc_; }

    constexpr void set_raw_state(u64 state, u64 inc) noexcept {
        state_ = state;
        inc_ = inc | 1ULL;
    }

    [[nodiscard]] constexpr bool operator==(const DeterministicRng&) const noexcept = default;

private:
    u64 state_{0ULL};
    u64 inc_{1ULL};
};

/// Deterministic 2D integer hash suitable for procedural tile variation and animation phasing.
[[nodiscard]] constexpr u32 hash_2d(u32 x, u32 y, u32 seed = 0U) noexcept {
    u32 h = x * 374761393U + y * 668265263U + seed * 1442695041U;
    h = (h ^ (h >> 13U)) * 1274126177U;
    return h ^ (h >> 16U);
}

/// SplitMix64 avalanche mixer for deriving independent deterministic sub-seeds (e.g. weather, loot).
[[nodiscard]] constexpr u64 mix_seed_u64(u64 value) noexcept {
    u64 z = value + 0x9E3779B97F4A7C15ULL;
    z = (z ^ (z >> 30U)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27U)) * 0x94D049BB133111EBULL;
    return z ^ (z >> 31U);
}

/// Deterministic 64-to-32-bit non-zero seed mixer derived from `mix_seed_u64`.
[[nodiscard]] constexpr u32 mix_seed_u32(u64 seed) noexcept {
    const u64 mixed64 = mix_seed_u64(seed);
    const u32 mixed32 = static_cast<u32>((mixed64 ^ (mixed64 >> 32U)) & 0xFFFFFFFFULL);
    return mixed32 != 0U ? mixed32 : 0x9E3779B9U;
}

/// Generates a non-deterministic runtime seed from monotonic and wall clocks with an optional salt.
[[nodiscard]] inline u64 make_runtime_seed(u64 salt = 0ULL) noexcept {
    const auto now_steady = static_cast<u64>(
        std::chrono::steady_clock::now().time_since_epoch().count());
    const auto now_sys = static_cast<u64>(
        std::chrono::system_clock::now().time_since_epoch().count());
    return mix_seed_u64(now_steady ^ (now_sys * 0x9E3779B97F4A7C15ULL) ^ salt);
}

}  // namespace wope
