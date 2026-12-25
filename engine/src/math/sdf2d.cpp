#include "wope/math/sdf2d.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace wope {

namespace {

constexpr f32 kQuantScale = 16.0F;
constexpr f32 kInvQuantScale = 1.0F / 16.0F;
constexpr f32 kEdtInf = 1.0e7F;
constexpr f32 kZInf = 1.0e20F;

void edt_1d(const f32* f, f32* out, i32 len, std::vector<i32>& v,
            std::vector<f32>& z) noexcept {
    i32 k = 0;
    v[0] = 0;
    z[0] = -kZInf;
    z[1] = kZInf;

    for (i32 q = 1; q < len; ++q) {
        const f32 qf = static_cast<f32>(q);
        const f32 fq = f[q] + qf * qf;
        while (true) {
            const i32 vk = v[static_cast<usize>(k)];
            const f32 vkf = static_cast<f32>(vk);
            const f32 fvk = f[vk] + vkf * vkf;
            const f32 s = (fq - fvk) / (2.0F * (qf - vkf));
            if (s <= z[static_cast<usize>(k)]) {
                --k;
                if (k < 0) {
                    k = 0;
                    v[0] = q;
                    z[0] = -kZInf;
                    z[1] = kZInf;
                    break;
                }
            } else {
                ++k;
                v[static_cast<usize>(k)] = q;
                z[static_cast<usize>(k)] = s;
                z[static_cast<usize>(k + 1)] = kZInf;
                break;
            }
        }
    }

    k = 0;
    for (i32 q = 0; q < len; ++q) {
        const f32 qf = static_cast<f32>(q);
        while (z[static_cast<usize>(k + 1)] < qf) {
            ++k;
        }
        const i32 vk = v[static_cast<usize>(k)];
        const f32 dq = qf - static_cast<f32>(vk);
        out[q] = dq * dq + f[vk];
    }
}

void compute_edt_2d(std::vector<f32>& field, u32 width, u32 height, std::vector<i32>& edt_v,
                    std::vector<f32>& edt_z, std::vector<f32>& col_in, std::vector<f32>& col_out,
                    std::vector<f32>& tmp) noexcept {
    const i32 w = static_cast<i32>(width);
    const i32 h = static_cast<i32>(height);
    const usize stride = static_cast<usize>(width);

    for (i32 x = 0; x < w; ++x) {
        for (i32 y = 0; y < h; ++y) {
            col_in[static_cast<usize>(y)] =
                field[static_cast<usize>(y) * stride + static_cast<usize>(x)];
        }
        edt_1d(col_in.data(), col_out.data(), h, edt_v, edt_z);
        for (i32 y = 0; y < h; ++y) {
            tmp[static_cast<usize>(y) * stride + static_cast<usize>(x)] =
                col_out[static_cast<usize>(y)];
        }
    }

    for (i32 y = 0; y < h; ++y) {
        const usize row = static_cast<usize>(y) * stride;
        edt_1d(&tmp[row], &field[row], w, edt_v, edt_z);
    }
}

}  // namespace

f32 evaluate_organic_zones_sdf(std::span<const OrganicZone2D> zones, Vec2 world_pos) noexcept {
    if (zones.empty()) {
        return 1000.0F;
    }
    f32 best = 1000.0F;
    for (const auto& z : zones) {
        const Vec2 d = world_pos - z.center;
        const f32 theta = std::atan2(d.y, d.x);
        const f32 wobble = 1.0F + 0.06F * std::sin(3.0F * theta + z.wobble_phase) +
                           0.035F * std::cos(5.0F * theta - z.wobble_phase * 0.7F);
        const f32 rx = std::max(8.0F, z.radius_x * wobble);
        const f32 ry = std::max(8.0F, z.radius_y * wobble);
        const f32 nx = d.x / rx;
        const f32 ny = d.y / ry;
        const f32 norm_r = std::sqrt(nx * nx + ny * ny);
        const f32 avg_r = 0.5F * (rx + ry);
        const f32 sdf = (norm_r - 1.0F) * avg_r;
        best = std::min(best, sdf);
    }
    return best;
}

SignedDistanceField2D SignedDistanceField2D::build_from_mask(u32 width, u32 height, f32 cell_size,
                                                             std::span<const u8> inside_mask,
                                                             Vec2 origin) {
    SignedDistanceField2D result{};
    const u32 max_i32_u = static_cast<u32>(std::numeric_limits<i32>::max());
    if (width == 0U || height == 0U || width > max_i32_u || height > max_i32_u ||
        !std::isfinite(cell_size) || cell_size <= 0.0F) {
        return result;
    }
    const usize total_cells = static_cast<usize>(width) * static_cast<usize>(height);
    if (inside_mask.size() != total_cells) {
        return result;
    }

    result.width_ = width;
    result.height_ = height;
    result.cell_size_ = cell_size;
    result.origin_ = origin;

    const usize max_dim = static_cast<usize>(std::max(width, height));
    std::vector<i32> edt_v(max_dim, 0);
    std::vector<f32> edt_z(max_dim + 1U, 0.0F);
    std::vector<f32> col_in(static_cast<usize>(height), 0.0F);
    std::vector<f32> col_out(static_cast<usize>(height), 0.0F);
    std::vector<f32> tmp(total_cells, 0.0F);

    std::vector<f32> dist_in_sq(total_cells, kEdtInf);
    std::vector<f32> dist_out_sq(total_cells, kEdtInf);
    for (usize idx = 0U; idx < total_cells; ++idx) {
        if (inside_mask[idx] != 0U) {
            dist_out_sq[idx] = 0.0F;
        } else {
            dist_in_sq[idx] = 0.0F;
        }
    }

    compute_edt_2d(dist_in_sq, width, height, edt_v, edt_z, col_in, col_out, tmp);
    compute_edt_2d(dist_out_sq, width, height, edt_v, edt_z, col_in, col_out, tmp);

    constexpr f32 kMinQ = static_cast<f32>(std::numeric_limits<i16>::min());
    constexpr f32 kMaxQ = static_cast<f32>(std::numeric_limits<i16>::max());
    result.sdf_q_.resize(total_cells);
    for (usize idx = 0U; idx < total_cells; ++idx) {
        const bool inside = inside_mask[idx] != 0U;
        const f32 sdf = inside ? ((std::sqrt(dist_in_sq[idx]) - 0.5F) * cell_size)
                               : -((std::sqrt(dist_out_sq[idx]) - 0.5F) * cell_size);
        const f32 clamped_q = std::clamp(sdf * kQuantScale, kMinQ, kMaxQ);
        result.sdf_q_[idx] = static_cast<i16>(std::lround(clamped_q));
    }

    return result;
}

f32 SignedDistanceField2D::sample_distance(Vec2 world_pos) const noexcept {
    if (empty()) {
        return 0.0F;
    }

    const f32 max_x = width_ > 1U ? static_cast<f32>(width_ - 2U) : 0.0F;
    const f32 max_y = height_ > 1U ? static_cast<f32>(height_ - 2U) : 0.0F;
    const f32 fx = std::clamp((world_pos.x - origin_.x) / cell_size_ - 0.5F, 0.0F, max_x);
    const f32 fy = std::clamp((world_pos.y - origin_.y) / cell_size_ - 0.5F, 0.0F, max_y);

    const usize x0 = static_cast<usize>(fx);
    const usize y0 = static_cast<usize>(fy);
    const usize x1 = std::min(x0 + 1U, static_cast<usize>(width_ - 1U));
    const usize y1 = std::min(y0 + 1U, static_cast<usize>(height_ - 1U));
    const f32 tx = fx - static_cast<f32>(x0);
    const f32 ty = fy - static_cast<f32>(y0);

    const usize stride = static_cast<usize>(width_);
    const usize row0 = y0 * stride;
    const usize row1 = y1 * stride;
    const f32 s00 = static_cast<f32>(sdf_q_[row0 + x0]) * kInvQuantScale;
    const f32 s10 = static_cast<f32>(sdf_q_[row0 + x1]) * kInvQuantScale;
    const f32 s01 = static_cast<f32>(sdf_q_[row1 + x0]) * kInvQuantScale;
    const f32 s11 = static_cast<f32>(sdf_q_[row1 + x1]) * kInvQuantScale;

    const f32 top = s00 + tx * (s10 - s00);
    const f32 bot = s01 + tx * (s11 - s01);
    return top + ty * (bot - top);
}

SdfSample2D SignedDistanceField2D::sample(Vec2 world_pos, Vec2 fallback_normal) const noexcept {
    if (empty()) {
        return SdfSample2D{.signed_distance = 0.0F, .inward_normal = fallback_normal};
    }

    const f32 sdf = sample_distance(world_pos);
    const f32 gx = sample_distance({world_pos.x + cell_size_, world_pos.y}) -
                   sample_distance({world_pos.x - cell_size_, world_pos.y});
    const f32 gy = sample_distance({world_pos.x, world_pos.y + cell_size_}) -
                   sample_distance({world_pos.x, world_pos.y - cell_size_});
    const f32 glen = std::sqrt(gx * gx + gy * gy);

    Vec2 inward_n = fallback_normal;
    if (glen > 1.0e-4F) {
        inward_n = Vec2{gx / glen, gy / glen};
    }

    return SdfSample2D{
        .signed_distance = sdf,
        .inward_normal = inward_n,
    };
}

}  // namespace wope
