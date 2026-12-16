#pragma once

/**
 * @file serializer.hpp
 * @brief Deterministic little-endian binary serializer and FNV-1a 64-bit state hashing.
 */

#include <bit>
#include <cstring>
#include <span>
#include <vector>

#include "wope/core/rng.hpp"
#include "wope/core/types.hpp"
#include "wope/math/math.hpp"

namespace wope::net {

[[nodiscard]] constexpr u64 fnv1a_64(std::span<const u8> data) noexcept {
    u64 hash = 14695981039346656037ULL;
    for (const u8 byte : data) {
        hash ^= static_cast<u64>(byte);
        hash *= 1099511628211ULL;
    }
    return hash;
}

class ByteWriter {
public:
    explicit ByteWriter(std::vector<u8>& target) noexcept : target_(&target) {}

    void write_u8(u8 value) { target_->push_back(value); }

    void write_u16(u16 value) {
        target_->push_back(static_cast<u8>(value & 0xFFU));
        target_->push_back(static_cast<u8>((value >> 8U) & 0xFFU));
    }

    void write_u32(u32 value) {
        target_->push_back(static_cast<u8>(value & 0xFFU));
        target_->push_back(static_cast<u8>((value >> 8U) & 0xFFU));
        target_->push_back(static_cast<u8>((value >> 16U) & 0xFFU));
        target_->push_back(static_cast<u8>((value >> 24U) & 0xFFU));
    }

    void write_u64(u64 value) {
        for (u32 shift = 0U; shift < 64U; shift += 8U) {
            target_->push_back(static_cast<u8>((value >> shift) & 0xFFULL));
        }
    }

    void write_i8(i8 value) { write_u8(static_cast<u8>(value)); }
    void write_i16(i16 value) { write_u16(static_cast<u16>(value)); }
    void write_i32(i32 value) { write_u32(static_cast<u32>(value)); }
    void write_bool(bool value) { write_u8(value ? 1U : 0U); }

    void write_f32(f32 value) {
        // Normalize -0.0F to +0.0F so identical arithmetic values always hash identically.
        const f32 normalized = (value == 0.0F) ? 0.0F : value;
        write_u32(std::bit_cast<u32>(normalized));
    }

    void write_vec2(const Vec2& v) {
        write_f32(v.x);
        write_f32(v.y);
    }

    void write_vec3(const Vec3& v) {
        write_f32(v.x);
        write_f32(v.y);
        write_f32(v.z);
    }

    void write_bytes(std::span<const u8> bytes) {
        target_->insert(target_->end(), bytes.begin(), bytes.end());
    }

    void write_rng(const DeterministicRng& rng) {
        write_u64(rng.raw_state());
        write_u64(rng.raw_inc());
    }

    [[nodiscard]] usize size() const noexcept { return target_->size(); }

private:
    std::vector<u8>* target_{nullptr};
};

class ByteReader {
public:
    explicit ByteReader(std::span<const u8> data) noexcept : data_(data) {}

    [[nodiscard]] bool ok() const noexcept { return ok_; }
    [[nodiscard]] usize offset() const noexcept { return offset_; }
    [[nodiscard]] usize remaining() const noexcept {
        return offset_ <= data_.size() ? (data_.size() - offset_) : 0U;
    }

    [[nodiscard]] u8 read_u8() noexcept {
        if (!require(1U)) {
            return 0U;
        }
        return data_[offset_++];
    }

    [[nodiscard]] u16 read_u16() noexcept {
        if (!require(2U)) {
            return 0U;
        }
        const u16 v = static_cast<u16>(static_cast<u16>(data_[offset_]) |
                                       (static_cast<u16>(data_[offset_ + 1U]) << 8U));
        offset_ += 2U;
        return v;
    }

    [[nodiscard]] u32 read_u32() noexcept {
        if (!require(4U)) {
            return 0U;
        }
        const u32 v = static_cast<u32>(data_[offset_]) |
                      (static_cast<u32>(data_[offset_ + 1U]) << 8U) |
                      (static_cast<u32>(data_[offset_ + 2U]) << 16U) |
                      (static_cast<u32>(data_[offset_ + 3U]) << 24U);
        offset_ += 4U;
        return v;
    }

    [[nodiscard]] u64 read_u64() noexcept {
        if (!require(8U)) {
            return 0ULL;
        }
        u64 v = 0ULL;
        for (u32 i = 0U; i < 8U; ++i) {
            v |= (static_cast<u64>(data_[offset_ + i]) << (i * 8U));
        }
        offset_ += 8U;
        return v;
    }

    [[nodiscard]] i8 read_i8() noexcept { return static_cast<i8>(read_u8()); }
    [[nodiscard]] i16 read_i16() noexcept { return static_cast<i16>(read_u16()); }
    [[nodiscard]] i32 read_i32() noexcept { return static_cast<i32>(read_u32()); }
    [[nodiscard]] bool read_bool() noexcept { return read_u8() != 0U; }
    [[nodiscard]] f32 read_f32() noexcept { return std::bit_cast<f32>(read_u32()); }

    [[nodiscard]] Vec2 read_vec2() noexcept {
        const f32 x = read_f32();
        const f32 y = read_f32();
        return Vec2{x, y};
    }

    [[nodiscard]] Vec3 read_vec3() noexcept {
        const f32 x = read_f32();
        const f32 y = read_f32();
        const f32 z = read_f32();
        return Vec3{x, y, z};
    }

    bool read_bytes(std::span<u8> out) noexcept {
        if (!require(out.size())) {
            return false;
        }
        if (!out.empty()) {
            std::memcpy(out.data(), data_.data() + offset_, out.size());
            offset_ += out.size();
        }
        return true;
    }

    void read_rng(DeterministicRng& rng) noexcept {
        const u64 state = read_u64();
        const u64 inc = read_u64();
        if (ok_) {
            rng.set_raw_state(state, inc);
        }
    }

private:
    bool require(usize bytes) noexcept {
        if (!ok_ || remaining() < bytes) {
            ok_ = false;
            return false;
        }
        return true;
    }

    std::span<const u8> data_{};
    usize offset_{0U};
    bool ok_{true};
};

}  // namespace wope::net
