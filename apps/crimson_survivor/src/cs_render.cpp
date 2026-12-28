#include "cs_render.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <string>

#include "cs_art.hpp"
#include "wope/core/rng.hpp"
#include "wope/ecs/components/sprite.hpp"
#include "wope/ecs/components/transform.hpp"
#include "wope/renderer/bitmap_font.hpp"
#include "wope/renderer/effects.hpp"
#include "wope/renderer/renderer.hpp"
#include "wope/renderer/ui.hpp"
#include "wope/renderer/weather_fx.hpp"

namespace crimson_survivor {

namespace {

using wope::Color;
using wope::RectF;
using wope::Vec2;

constexpr Color kPanelBg{16U, 14U, 24U, 255U};
constexpr Color kPanelAlt{28U, 22U, 38U, 255U};
constexpr Color kPanelBorder{84U, 66U, 102U, 255U};
constexpr Color kCrimson{224U, 46U, 68U, 255U};
constexpr Color kCrimsonDark{112U, 22U, 36U, 255U};
constexpr Color kGold{250U, 210U, 68U, 255U};
constexpr Color kCyan{86U, 214U, 252U, 255U};
constexpr Color kGreen{84U, 224U, 126U, 255U};
constexpr Color kWhite{244U, 244U, 250U, 255U};
constexpr Color kMuted{148U, 144U, 168U, 255U};
constexpr Color kShadow{10U, 8U, 16U, 255U};

void draw_icon(wope::Renderer& renderer, wope::TextureHandle icons_tex, wope::u32 icon_index,
               wope::f32 x, wope::f32 y, wope::f32 size = 12.0F) {
    if (!icons_tex.valid()) {
        return;
    }
    const RectF src =
        wope::components::sprite_grid_rect(icon_index, kIconCount, kIconSize, kIconSize);
    renderer.draw_texture(icons_tex, src, RectF{x, y, size, size});
}

[[nodiscard]] std::string format_time(wope::f32 sec) {
    const wope::u32 total = static_cast<wope::u32>(std::max(0.0F, sec));
    const wope::u32 mins = total / 60U;
    const wope::u32 secs = total % 60U;
    char buf[16]{};
    std::snprintf(buf, sizeof(buf), "%02u:%02u", mins, secs);
    return std::string(buf);
}

void draw_cutout_smoke_puff(wope::Renderer& renderer, Vec2 center, const SmokePuffFx& puff) {
    const wope::f32 t = std::clamp(puff.age / std::max(0.05F, puff.max_life), 0.0F, 1.0F);
    const wope::f32 r_f = puff.radius * (0.78F + 0.55F * t);
    const wope::i32 r = std::max<wope::i32>(2, static_cast<wope::i32>(std::round(r_f)));
    const wope::f32 side = puff.flip_x ? -1.0F : 1.0F;
    const wope::i32 cx = static_cast<wope::i32>(std::round(center.x));
    const wope::i32 cy = static_cast<wope::i32>(std::round(center.y));

    if (t < 0.28F) {
        // Dense dark rising core with secondary lobe and subtle mid-tone crest.
        renderer.draw_circle_filled({static_cast<wope::f32>(cx), static_cast<wope::f32>(cy)}, r,
                                    puff.dark_color);
        renderer.draw_circle_filled(
            {static_cast<wope::f32>(cx) + side * 2.0F, static_cast<wope::f32>(cy) - 1.0F},
            std::max<wope::i32>(1, r - 1), puff.dark_color);
        renderer.draw_circle_filled(
            {static_cast<wope::f32>(cx) - side, static_cast<wope::f32>(cy) - 1.0F},
            std::max<wope::i32>(1, r / 2), puff.mid_color);
        return;
    }

    if (t < 0.56F) {
        // Billowing mid-grey plume with dark underside and lightening crest.
        renderer.draw_circle_filled(
            {static_cast<wope::f32>(cx), static_cast<wope::f32>(cy) + 1.0F}, r, puff.dark_color);
        renderer.draw_circle_filled({static_cast<wope::f32>(cx), static_cast<wope::f32>(cy)}, r,
                                    puff.mid_color);
        renderer.draw_circle_filled(
            {static_cast<wope::f32>(cx) + side * 2.0F, static_cast<wope::f32>(cy) - 1.0F},
            std::max<wope::i32>(1, r - 1), puff.mid_color);
        renderer.draw_circle_filled(
            {static_cast<wope::f32>(cx) - side, static_cast<wope::f32>(cy) - 2.0F},
            std::max<wope::i32>(1, r / 2), puff.light_color);
        return;
    }

    // Stages 2 & 3: Cutout Bayer-dithered thinning light smoke (strictly opaque 1:1 pixels).
    const bool sparse = (t >= 0.80F);
    const wope::i32 r2 = r * r;
    for (wope::i32 dy = -r; dy <= r; ++dy) {
        for (wope::i32 dx = -r; dx <= r; ++dx) {
            const wope::i32 d2 = dx * dx + dy * dy;
            if (d2 > r2) {
                continue;
            }
            const wope::i32 px = cx + dx;
            const wope::i32 py = cy + dy;
            if (sparse) {
                if (((px & 1) == 0) && ((py & 1) == 0)) {
                    renderer.draw_point({static_cast<wope::f32>(px), static_cast<wope::f32>(py)},
                                        puff.light_color);
                }
            } else {
                if (((px + py) & 1) == 0) {
                    const Color col = (dy > 1) ? puff.mid_color : puff.light_color;
                    renderer.draw_point({static_cast<wope::f32>(px), static_cast<wope::f32>(py)},
                                        col);
                }
            }
        }
    }
}

}  // namespace

WorldFxRenderSystem::WorldFxRenderSystem(wope::Renderer& renderer, const CrimsonSimulation& sim,
                                         const SpriteAtlasHandles& textures,
                                         wope::TextureHandle cloud_shadow_tex)
    : renderer_(renderer),
      sim_(sim),
      textures_(textures),
      cloud_shadow_tex_(cloud_shadow_tex) {}

void WorldFxRenderSystem::render_ground(entt::registry& registry,
                                        const wope::components::WorldCanvasFrame& frame) {
    const Vec2 origin = frame.world_origin;
    const Vec2 canvas_sz{static_cast<wope::f32>(kWorldCanvasWidth),
                         static_cast<wope::f32>(kWorldCanvasHeight)};

    // 1. Persistent Garlic / Soul Eater aura indicator on ground beneath player.
    const GarlicVisualSnapshot garlic = sim_.active_garlic_aura();
    if (garlic.active) {
        const Vec2 sp = wope::components::snap_to_canvas_grid(garlic.center, origin);
        const Color ring_col = garlic.evolved ? Color{178U, 64U, 198U, 255U}
                                              : Color{114U, 186U, 108U, 255U};
        wope::fx::draw_dashed_circle(renderer_, sp, garlic.radius, ring_col, clock_sec_ * 0.9F, 32U);
        if (garlic.evolved) {
            wope::fx::draw_dashed_circle(renderer_, sp, garlic.radius - 3.0F, kCrimsonDark,
                                         -clock_sec_ * 1.4F, 24U);
        }
    }

    // 2. Boss dash telegraphs on ground (animated lane + pulsing shockwave target ring).
    for (const auto& tele : sim_.dash_telegraphs()) {
        const Vec2 s = wope::components::snap_to_canvas_grid(tele.start, origin);
        const Vec2 e = wope::components::snap_to_canvas_grid(tele.end, origin);
        const wope::f32 progress =
            1.0F - std::clamp(tele.life / std::max(0.001F, tele.max_life), 0.0F, 1.0F);
        const bool flash = (static_cast<wope::i32>(clock_sec_ * 20.0F) & 1) == 0;
        const Color c = flash ? kCrimson : kGold;
        renderer_.draw_line(s, e, c);
        renderer_.draw_line({s.x, s.y - 3.0F}, {e.x, e.y - 3.0F}, kCrimsonDark);
        renderer_.draw_line({s.x, s.y + 3.0F}, {e.x, e.y + 3.0F}, kCrimsonDark);
        wope::fx::draw_pulse_ring(renderer_, e, 16.0F, progress, c, kWhite);
        wope::fx::draw_dashed_circle(renderer_, e, 11.0F, c, clock_sec_ * 6.0F, 16U);
    }

    // 2b. Destructible prop ground shadows, scorch craters, and warm torch/barrel highlights.
    const Color shadow_col{14U, 12U, 22U, 255U};
    auto dview =
        registry.view<const DestructiblePropComponent, const wope::components::TransformComponent>();
    for (auto d : dview) {
        const auto& dp = dview.get<const DestructiblePropComponent>(d);
        const auto& tf = dview.get<const wope::components::TransformComponent>(d);
        const Vec2 sp =
            wope::components::snap_to_canvas_grid({tf.position.x, tf.position.y}, origin);
        if (!wope::components::is_visible_on_canvas(sp, {16.0F, 16.0F}, canvas_sz, 16.0F)) {
            continue;
        }
        if (dp.state == DestructibleState::Intact || dp.state == DestructibleState::Damaged) {
            renderer_.draw_rect_filled(RectF{sp.x + 3.0F, sp.y + 13.0F, 10.0F, 3.0F}, shadow_col);
            if (dp.kind == DestructiblePropKind::TorchBrazier) {
                const wope::f32 glow_r = 9.0F + std::sin(clock_sec_ * 7.0F + dp.flicker_phase);
                wope::fx::draw_dashed_circle(renderer_, {sp.x + 8.0F, sp.y + 12.0F}, glow_r,
                                             Color{136U, 78U, 30U, 255U}, clock_sec_ * 1.1F, 12U);
            } else if (dp.kind == DestructiblePropKind::CursedBarrel &&
                       dp.state == DestructibleState::Damaged) {
                const bool pulse = (static_cast<wope::i32>(clock_sec_ * 14.0F) & 1) == 0;
                wope::fx::draw_dashed_circle(renderer_, {sp.x + 8.0F, sp.y + 10.0F}, 11.0F,
                                             pulse ? kCrimson : kGold, clock_sec_ * 5.0F, 12U);
            }
        } else if (textures_.props.valid()) {
            const wope::u32 decal_idx = (dp.kind == DestructiblePropKind::CursedBarrel)
                                            ? prop_index::kScorchDecal
                                            : prop_index::kAshDecal;
            const RectF src = wope::components::sprite_grid_rect(decal_idx, kPropSheetCols,
                                                                 kPropSpriteSize, kPropSpriteSize);
            renderer_.draw_texture(textures_.props, src, RectF{sp.x, sp.y + 2.0F, 16.0F, 16.0F});
        }
    }

    // 3. Ground contact shadows under player & enemies + boss occult aura ring.
    if (sim_.player_entity() != entt::null && registry.valid(sim_.player_entity())) {
        const auto& ptf = registry.get<wope::components::TransformComponent>(sim_.player_entity());
        const Vec2 sp =
            wope::components::snap_to_canvas_grid({ptf.position.x + 8.0F, ptf.position.y + 14.0F},
                                                  origin);
        renderer_.draw_rect_filled(RectF{sp.x - 5.0F, sp.y - 1.0F, 10.0F, 3.0F}, shadow_col);
    }

    auto eview = registry.view<const EnemyComponent, const wope::components::TransformComponent>();
    for (auto e : eview) {
        const auto& ec = eview.get<const EnemyComponent>(e);
        const auto& tf = eview.get<const wope::components::TransformComponent>(e);
        const wope::f32 half_s = ec.is_boss ? 16.0F : 8.0F;
        const Vec2 sp = wope::components::snap_to_canvas_grid(
            {tf.position.x + half_s, tf.position.y + half_s * 1.85F}, origin);
        if (!wope::components::is_visible_on_canvas(sp, {32.0F, 32.0F}, canvas_sz, 32.0F)) {
            continue;
        }
        const wope::f32 sw = ec.is_boss ? 20.0F : 10.0F;
        renderer_.draw_rect_filled(RectF{sp.x - sw * 0.5F, sp.y - 1.0F, sw, 3.0F}, shadow_col);

        if (ec.kind == EnemyKind::FinalBoss) {
            const Vec2 bc = wope::components::snap_to_canvas_grid(
                {tf.position.x + 16.0F, tf.position.y + 16.0F}, origin);
            const wope::u8 phase =
                registry.all_of<BossComponent>(e) ? registry.get<BossComponent>(e).phase : 1U;
            const wope::f32 aura_r = 22.0F + static_cast<wope::f32>(phase) * 4.0F +
                                     std::sin(clock_sec_ * 5.0F) * 2.0F;
            wope::fx::draw_dashed_circle(renderer_, bc, aura_r, phase == 3U ? kGold : kCrimson,
                                         clock_sec_ * (1.2F + static_cast<wope::f32>(phase) * 0.6F),
                                         24U);
        }
    }
}

void WorldFxRenderSystem::update(entt::registry& registry, wope::f32 /*dt*/) {
    const Vec2 viewport{static_cast<wope::f32>(kScreenWidth),
                        static_cast<wope::f32>(kPlayfieldHeight)};
    const auto cam = wope::components::resolve_primary_camera(registry);
    const auto frame = wope::components::compute_world_canvas_frame(cam.position, viewport, cam.zoom);
    const Vec2 origin = frame.world_origin;
    const Vec2 canvas_sz{static_cast<wope::f32>(kWorldCanvasWidth),
                         static_cast<wope::f32>(kWorldCanvasHeight)};

    // 1. Hit-flash indicators & elite/mini-boss inline HP bars.
    auto eview = registry.view<const EnemyComponent, const wope::components::TransformComponent>();
    for (auto e : eview) {
        const auto& ec = eview.get<const EnemyComponent>(e);
        const auto& tf = eview.get<const wope::components::TransformComponent>(e);
        const wope::f32 size = ec.is_boss ? 32.0F : 16.0F;
        const Vec2 sp = wope::components::snap_to_canvas_grid({tf.position.x, tf.position.y},
                                                              origin);
        if (!wope::components::is_visible_on_canvas(sp, {size, size}, canvas_sz, 16.0F)) {
            continue;
        }
        if (ec.hit_flash_timer > 0.0F) {
            renderer_.draw_rect_outline(RectF{sp.x + 2.0F, sp.y + 2.0F, size - 4.0F, size - 4.0F},
                                        kWhite);
        }
        if ((ec.kind == EnemyKind::Knight || ec.kind == EnemyKind::Gargoyle ||
             ec.kind == EnemyKind::Necromancer || ec.kind == EnemyKind::VampireSpawn ||
             ec.kind == EnemyKind::MiniBoss) &&
            ec.hp < ec.max_hp) {
            const wope::f32 bar_w = ec.is_boss ? 26.0F : 14.0F;
            const wope::f32 ratio = std::clamp(ec.hp / std::max(1.0F, ec.max_hp), 0.0F, 1.0F);
            const wope::f32 bx = sp.x + (size - bar_w) * 0.5F;
            const wope::f32 by = sp.y - 4.0F;
            renderer_.draw_rect_filled(RectF{bx, by, bar_w, 3.0F}, kShadow);
            renderer_.draw_rect_filled(RectF{bx + 1.0F, by + 1.0F, (bar_w - 2.0F) * ratio, 1.0F},
                                       kCrimson);
        }
    }

    // 1b. Destructible prop hit-flash & primed explosive barrel warning outlines.
    auto dview =
        registry.view<const DestructiblePropComponent, const wope::components::TransformComponent>();
    for (auto d : dview) {
        const auto& dp = dview.get<const DestructiblePropComponent>(d);
        const bool primed_barrel =
            (dp.kind == DestructiblePropKind::CursedBarrel && dp.state == DestructibleState::Damaged);
        if (dp.hit_flash_timer <= 0.0F && !primed_barrel) {
            continue;
        }
        const auto& tf = dview.get<const wope::components::TransformComponent>(d);
        const Vec2 sp =
            wope::components::snap_to_canvas_grid({tf.position.x, tf.position.y}, origin);
        if (!wope::components::is_visible_on_canvas(sp, {16.0F, 16.0F}, canvas_sz, 8.0F)) {
            continue;
        }
        if (dp.hit_flash_timer > 0.0F) {
            renderer_.draw_rect_outline(RectF{sp.x + 2.0F, sp.y + 2.0F, 12.0F, 12.0F}, kWhite);
        } else if (primed_barrel && ((static_cast<wope::i32>(clock_sec_ * 12.0F) & 1) == 0)) {
            renderer_.draw_rect_outline(RectF{sp.x + 3.0F, sp.y + 3.0F, 10.0F, 11.0F}, kGold);
        }
    }

    // 2. Compact under-feet player HP & Dash meter + hurt flash.
    if (sim_.player_entity() != entt::null && registry.valid(sim_.player_entity())) {
        const auto& p = sim_.player();
        const auto& ptf = registry.get<wope::components::TransformComponent>(sim_.player_entity());
        const Vec2 sp = wope::components::snap_to_canvas_grid({ptf.position.x, ptf.position.y},
                                                              origin);
        if (p.hit_flash_timer > 0.0F) {
            renderer_.draw_rect_outline(RectF{sp.x + 1.0F, sp.y + 1.0F, 14.0F, 14.0F}, kCrimson);
        }
        const wope::f32 hp_ratio = std::clamp(p.hp / std::max(1.0F, p.max_hp), 0.0F, 1.0F);
        renderer_.draw_rect_filled(RectF{sp.x, sp.y + 17.0F, 16.0F, 3.0F}, kShadow);
        renderer_.draw_rect_filled(RectF{sp.x + 1.0F, sp.y + 18.0F, 14.0F * hp_ratio, 1.0F},
                                   hp_ratio > 0.30F ? kCrimson : kGold);
        // Thin cyan dash readiness bar right below HP bar.
        const wope::f32 dash_ratio =
            p.dash_cooldown <= 0.0F ? 1.0F : std::clamp(1.0F - (p.dash_cooldown / 1.65F), 0.0F, 1.0F);
        renderer_.draw_rect_filled(RectF{sp.x + 1.0F, sp.y + 20.0F, 14.0F * dash_ratio, 1.0F},
                                   dash_ratio >= 0.99F ? kCyan : Color{56U, 88U, 118U, 255U});
    }

    // 3. Orbiting Grimoires / Unholy Vespers sprites + sparkle trail.
    const auto orbitals = sim_.active_orbitals();
    for (const auto& orb : orbitals) {
        const Vec2 sp = wope::components::snap_to_canvas_grid(orb.pos, origin);
        if (textures_.props.valid()) {
            const RectF src = wope::components::sprite_grid_rect(
                orb.evolved ? prop_index::kUnholyVespers : prop_index::kGrimoire, kPropSheetCols,
                kPropSpriteSize, kPropSpriteSize);
            renderer_.draw_texture(textures_.props, src, RectF{sp.x - 8.0F, sp.y - 8.0F, 16.0F, 16.0F});
        } else {
            renderer_.draw_circle_filled(sp, 5, orb.evolved ? kCrimson : kGold);
        }
    }

    // 4. Whip Slash Crescents.
    for (const auto& sl : sim_.slash_fx()) {
        const wope::f32 t = std::clamp(sl.life / std::max(0.001F, sl.max_life), 0.0F, 1.0F);
        const Vec2 c = wope::components::snap_to_canvas_grid(sl.origin, origin);
        const wope::f32 hw = sl.half_width * (0.75F + 0.25F * t);
        const wope::f32 hh = sl.half_height * t;
        const Color outer = sl.evolved ? kCrimson : Color{216U, 224U, 240U, 255U};
        const Color core = sl.evolved ? kGold : kWhite;
        // Layered pixel-art slash blades.
        renderer_.draw_rect_filled(RectF{c.x - hw, c.y - hh * 0.55F, hw * 2.0F, std::max(2.0F, hh)},
                                   outer);
        renderer_.draw_rect_filled(
            RectF{c.x - hw * 0.85F, c.y - hh * 0.25F, hw * 1.7F, std::max(1.0F, hh * 0.5F)}, core);
        // Tip gleam
        const wope::f32 tip_x = c.x + sl.dir_x * hw;
        renderer_.draw_line({tip_x, c.y - hh}, {tip_x + sl.dir_x * 4.0F, c.y}, core);
        renderer_.draw_line({tip_x, c.y + hh}, {tip_x + sl.dir_x * 4.0F, c.y}, core);
    }

    // 5. Pulse Rings (Garlic, Thunder Loop, Rosary, Boss Nova).
    for (const auto& pr : sim_.pulse_rings()) {
        const wope::f32 progress =
            1.0F - std::clamp(pr.life / std::max(0.001F, pr.max_life), 0.0F, 1.0F);
        const Vec2 c = wope::components::snap_to_canvas_grid(pr.center, origin);
        wope::fx::draw_pulse_ring(renderer_, c, pr.radius, progress, pr.color, kWhite);
    }

    // 6. Sky Lightning Bolts.
    for (const auto& bolt : sim_.lightning_fx()) {
        const Vec2 dst = wope::components::snap_to_canvas_grid(bolt.target, origin);
        const Color main_col = bolt.evolved ? kGold : kCyan;
        const wope::u32 bolt_seed = wope::hash_2d(
            static_cast<wope::u32>(static_cast<wope::i32>(std::round(bolt.target.x))),
            static_cast<wope::u32>(static_cast<wope::i32>(std::round(bolt.target.y))),
            0xB017U);
        const Vec2 src{dst.x + ((bolt_seed & 1U) != 0U ? -8.0F : 8.0F), dst.y - 160.0F};
        wope::fx::draw_lightning_bolt(renderer_, src, dst, main_col, kWhite, 6U, 6.0F, bolt_seed);
        renderer_.draw_circle_outline(dst, static_cast<wope::i32>(bolt.radius * 0.6F), kWhite);
        renderer_.draw_circle_outline(dst, static_cast<wope::i32>(bolt.radius), main_col);
    }

    // 7. Multi-lobe explosions (Boss, Mini-Boss & Explosive Cursed Barrels).
    for (const auto& ex : sim_.explosions()) {
        const wope::f32 prog =
            1.0F - std::clamp(ex.life / std::max(0.001F, ex.max_life), 0.0F, 1.0F);
        const Vec2 c = wope::components::snap_to_canvas_grid(ex.center, origin);
        wope::fx::draw_multi_lobe_fireball(renderer_, c, static_cast<wope::i32>(ex.max_radius),
                                           ex.max_radius * 0.45F, ex.spin, prog);
    }

    // 7b. Radial pixel bursts (prop shatter, crit strikes, dash launch, boss waves).
    for (const auto& rb : sim_.radial_bursts()) {
        const wope::f32 progress =
            1.0F - std::clamp(rb.life / std::max(0.001F, rb.max_life), 0.0F, 1.0F);
        const Vec2 c = wope::components::snap_to_canvas_grid(rb.center, origin);
        if (!wope::components::is_visible_on_canvas(c, {rb.outer_r * 2.0F, rb.outer_r * 2.0F},
                                                    canvas_sz, rb.outer_r + 8.0F)) {
            continue;
        }
        const wope::f32 inner = rb.inner_r + (rb.outer_r - rb.inner_r) * (progress * 0.55F);
        const wope::f32 outer = rb.inner_r + (rb.outer_r - rb.inner_r) * (0.45F + 0.55F * progress);
        wope::fx::draw_radial_burst(renderer_, c, inner, outer, rb.ray_count, rb.phase, rb.color);
    }

    // 7c. Crisp weapon impact flashes.
    for (const auto& imp : sim_.impact_flashes()) {
        const wope::f32 remain = std::clamp(imp.life / std::max(0.001F, imp.max_life), 0.0F, 1.0F);
        const Vec2 c = wope::components::snap_to_canvas_grid(imp.pos, origin);
        if (!wope::components::is_visible_on_canvas(c, {20.0F, 20.0F}, canvas_sz, 16.0F)) {
            continue;
        }
        const wope::f32 r = std::max(2.0F, imp.radius * remain);
        const wope::f32 phase = static_cast<wope::f32>(imp.seed & 15U) * 0.2F;
        wope::fx::draw_radial_burst(renderer_, c, 1.0F, r, 4U, phase, imp.color);
        renderer_.draw_rect_filled(RectF{c.x - 1.0F, c.y - 1.0F, 2.0F, 2.0F}, kWhite);
    }

    // 8. Particle bursts.
    sim_.particles().render(renderer_, origin, canvas_sz, 1.0F);

    // 8b. Lingering dark-to-light rising smoke plumes from destroyed props & fallen foes.
    for (const auto& puff : sim_.smoke_puffs()) {
        const Vec2 c = wope::components::snap_to_canvas_grid(puff.pos, origin);
        if (!wope::components::is_visible_on_canvas(c, {20.0F, 20.0F}, canvas_sz, 16.0F)) {
            continue;
        }
        draw_cutout_smoke_puff(renderer_, c, puff);
    }

    // 9. Floating damage & heal numbers.
    sim_.floating_text().render(renderer_, origin, canvas_sz, 1.0F);

    // 10. Gothic atmosphere: drifting cloud shadows & moonlight/blood-moon motes.
    if (cloud_shadow_tex_.valid()) {
        wope::fx::draw_drifting_cloud_shadows(
            renderer_, cloud_shadow_tex_, origin, canvas_sz, clock_sec_,
            wope::fx::CloudShadowLayerConfig{
                .cloud_count = 6U,
                .world_size = {kArenaWidthF, kArenaHeightF},
                .texture_size = {128.0F, 72.0F},
                .pixels_per_unit = 1.0F,
                .base_drift_x = 14.0F,
                .drift_x_step = 2.6F,
                .base_drift_y = 4.5F,
                .drift_y_alt = 2.0F,
            });
    }
    const bool boss_active = sim_.state().final_boss_spawned && !sim_.state().final_boss_defeated;
    wope::fx::draw_parallax_motes(
        renderer_, origin, canvas_sz, clock_sec_,
        wope::fx::AmbientMotesConfig{
            .count = boss_active ? 32U : 18U,
            .pixels_per_unit = 1.0F,
            .parallax = 0.72F,
            .drift_vel = {boss_active ? 16.0F : 9.0F, -10.0F},
            .sway_amp = {3.0F, 4.0F},
            .sway_freq = {1.2F, 1.8F},
            .pixel_size = 1.0F,
            .primary_color = boss_active ? kCrimson : Color{164U, 186U, 232U, 255U},
            .highlight_color = boss_active ? kGold : kWhite,
        });

    // 11. Optional debug colliders & pickup radius overlay (B / F1).
    if (debug_overlay_) {
        if (sim_.player_entity() != entt::null && registry.valid(sim_.player_entity())) {
            const auto& ptf =
                registry.get<wope::components::TransformComponent>(sim_.player_entity());
            const Vec2 pc = wope::components::snap_to_canvas_grid(
                {ptf.position.x + 8.0F, ptf.position.y + 8.0F}, origin);
            const auto stats = sim_.compute_player_stats();
            renderer_.draw_circle_outline(pc, 6, kGreen);
            renderer_.draw_circle_outline(pc, static_cast<wope::i32>(stats.pickup_radius), kCyan);
        }
        for (auto e : eview) {
            const auto& ec = eview.get<const EnemyComponent>(e);
            const auto& tf = eview.get<const wope::components::TransformComponent>(e);
            const wope::f32 hs = ec.is_boss ? 16.0F : 8.0F;
            const Vec2 ep = wope::components::snap_to_canvas_grid(
                {tf.position.x + hs, tf.position.y + hs}, origin);
            renderer_.draw_circle_outline(ep, static_cast<wope::i32>(ec.radius), kCrimson);
        }
        for (auto d : dview) {
            const auto& dp = dview.get<const DestructiblePropComponent>(d);
            if (dp.state != DestructibleState::Intact && dp.state != DestructibleState::Damaged) {
                continue;
            }
            const auto& tf = dview.get<const wope::components::TransformComponent>(d);
            const Vec2 dp_pos = wope::components::snap_to_canvas_grid(
                {tf.position.x + 8.0F, tf.position.y + 8.0F}, origin);
            renderer_.draw_circle_outline(dp_pos, static_cast<wope::i32>(dp.radius), kGold);
        }
    }
}

void render_hud_bar(wope::Renderer& renderer, const CrimsonSimulation& sim,
                    const SpriteAtlasHandles& textures, bool muted) {
    const auto& gs = sim.state();
    const auto& p = sim.player();
    const auto& inv = sim.inventory();

    // Background bar + bottom border.
    renderer.draw_rect_filled(RectF{0.0F, 0.0F, static_cast<wope::f32>(kScreenWidth),
                                    static_cast<wope::f32>(kHudHeight)},
                              kPanelBg);
    renderer.draw_rect_filled(
        RectF{0.0F, static_cast<wope::f32>(kHudHeight - 1U), static_cast<wope::f32>(kScreenWidth),
              1.0F},
        kPanelBorder);

    // Full-width XP progress strip across top 5px!
    const wope::f32 xp_ratio =
        std::clamp(static_cast<wope::f32>(p.xp) / static_cast<wope::f32>(std::max(1U, p.xp_to_next)),
                   0.0F, 1.0F);
    wope::ui::draw_progress_bar(renderer, RectF{0.0F, 0.0F, static_cast<wope::f32>(kScreenWidth), 5.0F},
                                xp_ratio, kCyan, Color{24U, 26U, 42U, 255U}, kPanelBorder);

    // Left: Owned Weapons icon slots (12x12 each).
    wope::f32 wx = 4.0F;
    for (wope::u32 i = 0U; i < static_cast<wope::u32>(WeaponType::Count); ++i) {
        const wope::u8 lv = inv.weapon_levels[i];
        if (lv == 0U) {
            continue;
        }
        draw_icon(renderer, textures.icons, i, wx, 7.0F, 12.0F);
        if (lv >= kEvolvedWeaponLevel) {
            renderer.draw_rect_outline(RectF{wx - 1.0F, 6.0F, 14.0F, 14.0F}, kGold);
            wope::draw_pixel_text(renderer, {wx + 8.0F, 15.0F}, "*", kGold, 1);
        } else {
            char lv_buf[4]{};
            std::snprintf(lv_buf, sizeof(lv_buf), "%u", static_cast<unsigned>(lv));
            wope::ui::draw_shadowed_text(renderer, {wx + 8.0F, 14.0F}, lv_buf, kWhite, kShadow, 1);
        }
        wx += 14.0F;
    }

    // Compact passive pips next to weapons (8x8 @ 9px pitch fits up to 6 passives cleanly).
    wx += 2.0F;
    for (wope::u32 i = 0U; i < static_cast<wope::u32>(PassiveType::Count); ++i) {
        const wope::u8 lv = inv.passive_levels[i];
        if (lv == 0U || wx > 136.0F) {
            continue;
        }
        draw_icon(renderer, textures.icons, static_cast<wope::u32>(WeaponType::Count) + i, wx, 11.0F,
                  8.0F);
        wx += 9.0F;
    }

    // Center: Survival Timer & Wave / Boss tag.
    const std::string clock_str = format_time(gs.elapsed_sec);
    const Color clock_col = gs.final_boss_spawned ? kCrimson : kWhite;
    wope::ui::draw_centered_shadowed_text(renderer, static_cast<wope::f32>(kScreenWidth) * 0.5F,
                                          7.0F, clock_str, clock_col, kShadow, 1);
    char wave_buf[24]{};
    if (gs.final_boss_spawned) {
        std::snprintf(wave_buf, sizeof(wave_buf), "BOSS");
    } else {
        std::snprintf(wave_buf, sizeof(wave_buf), "W%u", gs.wave_index + 1U);
    }
    wope::ui::draw_centered_shadowed_text(renderer, static_cast<wope::f32>(kScreenWidth) * 0.5F,
                                          15.0F, wave_buf, gs.final_boss_spawned ? kGold : kMuted,
                                          kShadow, 1);

    // Right: Level, Kills, HP, Mute indicator.
    char right_top[48]{};
    std::snprintf(right_top, sizeof(right_top), "LV:%u  K:%u", p.level, gs.kill_count);
    wope::ui::draw_shadowed_text(renderer, {208.0F, 7.0F}, right_top, kGold, kShadow, 1);

    char hp_buf[48]{};
    std::snprintf(hp_buf, sizeof(hp_buf), "HP:%d/%d%s", static_cast<int>(std::ceil(p.hp)),
                  static_cast<int>(std::round(p.max_hp)), muted ? " [MUTE]" : "");
    wope::ui::draw_shadowed_text(renderer, {208.0F, 15.0F}, hp_buf,
                                 (p.hp / std::max(1.0F, p.max_hp)) > 0.30F ? kGreen : kCrimson,
                                 kShadow, 1);
}

void render_ui_overlays(wope::Renderer& renderer, const CrimsonSimulation& sim,
                        const SpriteAtlasHandles& textures, wope::f32 ui_clock_sec,
                        bool debug_overlay) {
    const auto& gs = sim.state();
    const auto& p = sim.player();
    const auto& inv = sim.inventory();
    const RectF playfield{0.0F, static_cast<wope::f32>(kHudHeight),
                          static_cast<wope::f32>(kScreenWidth),
                          static_cast<wope::f32>(kPlayfieldHeight)};

    // 0. Cutout-safe 2D screen SFX: action speedlines & pulsing low-HP / boss danger vignette.
    const SpeedlinesSnapshot speed = sim.compute_speedlines_state();
    if (speed.intensity > 0.01F) {
        wope::fx::draw_screen_speedlines(renderer, static_cast<wope::i32>(kScreenWidth),
                                         static_cast<wope::i32>(kScreenHeight), speed.intensity,
                                         ui_clock_sec, speed.color);
    }
    const wope::f32 danger = sim.compute_danger_vignette_intensity();
    if (danger > 0.01F) {
        wope::fx::draw_screen_danger_vignette(renderer, static_cast<wope::i32>(kScreenWidth),
                                              static_cast<wope::i32>(kScreenHeight), danger,
                                              ui_clock_sec, Color{220U, 32U, 42U, 255U});
    }

    // 1. Cutout-safe screen flash effects.
    if (gs.lightning_flash_timer > 0.0F) {
        wope::fx::draw_screen_lightning_flash(renderer, playfield, gs.lightning_flash_timer, 1.0F);
    }
    if (gs.impact_flash_timer > 0.0F) {
        wope::fx::draw_screen_impact_flash(renderer, playfield, gs.impact_flash_timer, 1.0F);
    }

    // 2. Event announcement banner during gameplay.
    if (gs.phase == GamePhase::Playing && gs.banner.active()) {
        wope::ui::draw_banner(renderer, gs.banner, 160.0F, 30.0F, 304.0F, kPanelBg, kShadow);
    }

    // 3. Dedicated Boss Health Bar at bottom of playfield (Mini-Boss & Final Boss)!
    const BossHudSnapshot boss_bar = sim.boss_hud();
    if (gs.phase == GamePhase::Playing && boss_bar.active) {
        const wope::f32 bw = 228.0F;
        const wope::f32 bx = (static_cast<wope::f32>(kScreenWidth) - bw) * 0.5F;
        const wope::f32 by = 216.0F;
        wope::ui::draw_panel(renderer, RectF{bx - 4.0F, by - 11.0F, bw + 8.0F, 22.0F}, kPanelBg,
                             boss_bar.is_final_boss ? kCrimson : kGold);

        char title[64]{};
        if (boss_bar.is_final_boss) {
            const char* pstr =
                (boss_bar.phase == 1U) ? "I" : (boss_bar.phase == 2U ? "II" : "III");
            std::snprintf(title, sizeof(title), "LORD MALAKOR - PHASE %s", pstr);
        } else {
            std::snprintf(title, sizeof(title), "BLOOD WARDEN (MINI-BOSS)");
        }
        wope::ui::draw_centered_shadowed_text(renderer, 160.0F, by - 8.0F, title,
                                              boss_bar.is_final_boss ? kGold : kWhite, kShadow, 1);

        const wope::f32 ratio = std::clamp(boss_bar.hp / std::max(1.0F, boss_bar.max_hp), 0.0F, 1.0F);
        // Phase transition tick marks at 30% and 65% HP for Lord Malakor.
        if (boss_bar.is_final_boss) {
            static constexpr std::array<wope::f32, 2> kBossPhaseMarkers{0.30F, 0.65F};
            wope::ui::draw_marked_progress_bar(renderer, RectF{bx, by, bw, 8.0F}, ratio, kCrimson,
                                               Color{26U, 14U, 22U, 255U}, kPanelBorder,
                                               kBossPhaseMarkers, kGold);
        } else {
            wope::ui::draw_progress_bar(renderer, RectF{bx, by, bw, 8.0F}, ratio,
                                        Color{214U, 86U, 54U, 255U}, Color{26U, 14U, 22U, 255U},
                                        kPanelBorder);
        }
    }

    // Debug status badge in top-left below HUD (never overlaps bottom boss bar).
    if (debug_overlay && gs.phase == GamePhase::Playing) {
        char dbg[64]{};
        std::snprintf(dbg, sizeof(dbg), "EN:%u GEM:%u T:%u", sim.active_enemy_count(),
                      sim.active_gem_count(), gs.tick_count);
        wope::ui::draw_panel(renderer, RectF{4.0F, 28.0F, 118.0F, 12.0F}, kPanelBg, kCyan);
        wope::draw_pixel_text(renderer, {8.0F, 32.0F}, dbg, kCyan, 1);
    }

    // 4. TITLE SCREEN (Hero selection + start prompt)
    if (gs.phase == GamePhase::Title) {
        wope::ui::draw_panel(renderer, RectF{16.0F, 14.0F, 288.0F, 212.0F}, kPanelBg, kCrimson);
        renderer.draw_rect_outline(RectF{18.0F, 16.0F, 284.0F, 208.0F}, kCrimsonDark);

        wope::ui::draw_centered_shadowed_text(renderer, 160.0F, 24.0F, "CRIMSON SURVIVOR", kCrimson,
                                              kShadow, 2);
        wope::ui::draw_centered_shadowed_text(renderer, 160.0F, 40.0F,
                                              "WOPE ENGINE - VAMPIRE SURVIVAL ROGUELITE", kGold,
                                              kShadow, 1);
        wope::ui::draw_centered_shadowed_text(renderer, 160.0F, 52.0F,
                                              "SELECT YOUR HUNTER (LEFT / RIGHT)", kMuted, kShadow,
                                              1);

        // 3 Hero cards
        for (wope::u32 i = 0U; i < static_cast<wope::u32>(HeroId::Count); ++i) {
            const auto hid = static_cast<HeroId>(i);
            const HeroSpec& spec = hero_spec(hid);
            const bool selected = (gs.selected_hero == hid);
            const wope::f32 cx = 26.0F + static_cast<wope::f32>(i) * 92.0F;
            const RectF card{cx, 64.0F, 84.0F, 102.0F};
            wope::ui::draw_panel(renderer, card, selected ? kPanelAlt : kPanelBg,
                                 selected ? kGold : kPanelBorder);
            if (selected) {
                renderer.draw_rect_outline(RectF{card.x - 1.0F, card.y - 1.0F, card.w + 2.0F,
                                                 card.h + 2.0F},
                                           spec.accent_color);
            }

            // Hero sprite preview (scaled 2x cleanly to 32x32).
            if (textures.heroes.valid()) {
                const wope::u32 frame_idx =
                    selected ? (static_cast<wope::u32>(ui_clock_sec * 4.5F) % 2U) : 0U;
                renderer.draw_texture(
                    textures.heroes,
                    RectF{static_cast<wope::f32>(frame_idx * 16U), static_cast<wope::f32>(i * 16U),
                          16.0F, 16.0F},
                    RectF{cx + 26.0F, 72.0F, 32.0F, 32.0F});
            }

            wope::ui::draw_centered_shadowed_text(renderer, cx + 42.0F, 108.0F, spec.name,
                                                  selected ? kGold : kWhite, kShadow, 1);
            wope::ui::draw_centered_shadowed_text(renderer, cx + 42.0F, 117.0F, spec.title,
                                                  spec.accent_color, kShadow, 1);

            // Starting weapon icon + name.
            const auto& wm = weapon_meta(spec.starting_weapon);
            draw_icon(renderer, textures.icons, static_cast<wope::u32>(spec.starting_weapon),
                      cx + 6.0F, 128.0F, 12.0F);
            wope::ui::draw_shadowed_text(renderer, {cx + 21.0F, 132.0F}, wm.name, kWhite, kShadow,
                                         1);

            char stat_buf[32]{};
            std::snprintf(stat_buf, sizeof(stat_buf), "HP:%d  SPD:%d",
                          static_cast<int>(spec.max_hp), static_cast<int>(spec.move_speed));
            wope::ui::draw_centered_shadowed_text(renderer, cx + 42.0F, 147.0F, stat_buf, kMuted,
                                                  kShadow, 1);
            const char* perk = (hid == HeroId::Hunter)
                                   ? "+5% MIGHT"
                                   : (hid == HeroId::Arcanist ? "-12% COOLDOWN" : "+2 ARMOR");
            wope::ui::draw_centered_shadowed_text(renderer, cx + 42.0F, 156.0F, perk, kGreen,
                                                  kShadow, 1);
        }

        const bool blink = (static_cast<wope::i32>(ui_clock_sec * 3.0F) & 1) == 0;
        wope::ui::draw_centered_shadowed_text(renderer, 160.0F, 178.0F,
                                              "PRESS ENTER OR SPACE TO HUNT",
                                              blink ? kGold : kWhite, kShadow, 1);
        wope::ui::draw_centered_shadowed_text(renderer, 160.0F, 194.0F,
                                              "WASD/ARROWS: MOVE  SPACE/SHIFT: DASH  1-3: UPGRADE",
                                              kMuted, kShadow, 1);
        wope::ui::draw_centered_shadowed_text(
            renderer, 160.0F, 205.0F, "AUTO-FIRE WEAPONS  -  DEFEAT LORD MALAKOR AT 03:00",
            kCrimson, kShadow, 1);
        return;
    }

    // 5. LEVEL-UP 3-CARD UPGRADE DRAFT MODAL
    if (gs.phase == GamePhase::LevelUp) {
        wope::ui::draw_panel(renderer, RectF{24.0F, 26.0F, 272.0F, 194.0F}, kPanelBg, kGold);
        renderer.draw_rect_outline(RectF{26.0F, 28.0F, 268.0F, 190.0F}, kCrimsonDark);

        char hdr[48]{};
        std::snprintf(hdr, sizeof(hdr), "LEVEL %u - CHOOSE AN UPGRADE", p.level);
        wope::ui::draw_centered_shadowed_text(renderer, 160.0F, 35.0F, hdr, kGold, kShadow, 1);

        for (wope::u32 i = 0U; i < gs.choice_count; ++i) {
            const UpgradeChoice& ch = gs.choices[i];
            const bool selected = (i == gs.selected_choice);
            const wope::f32 cy = 50.0F + static_cast<wope::f32>(i) * 48.0F;
            const RectF card{36.0F, cy, 248.0F, 42.0F};

            const Color border = ch.is_evolution ? kGold : (selected ? kCyan : kPanelBorder);
            wope::ui::draw_panel(renderer, card, selected ? kPanelAlt : Color{20U, 18U, 30U, 255U},
                                 border);
            if (selected) {
                renderer.draw_rect_outline(
                    RectF{card.x - 1.0F, card.y - 1.0F, card.w + 2.0F, card.h + 2.0F}, kWhite);
            }

            // Icon (scaled 2x = 24x24).
            const wope::u32 icon_idx =
                ch.is_weapon ? static_cast<wope::u32>(ch.weapon)
                             : (static_cast<wope::u32>(WeaponType::Count) +
                                static_cast<wope::u32>(ch.passive));
            draw_icon(renderer, textures.icons, icon_idx, 44.0F, cy + 9.0F, 24.0F);

            // Title & hotkey tag.
            char title_line[64]{};
            std::snprintf(title_line, sizeof(title_line), "[%u] %.*s", i + 1U,
                          static_cast<int>(ch.title.size()), ch.title.data());
            wope::ui::draw_shadowed_text(
                renderer, {76.0F, cy + 8.0F}, title_line,
                ch.is_evolution ? kGold : (selected ? kWhite : Color{216U, 220U, 232U, 255U}),
                kShadow, 1);

            // Badge (EVOLUTION / NEW / LV X).
            char badge[24]{};
            Color badge_col = kCyan;
            if (ch.is_evolution) {
                std::snprintf(badge, sizeof(badge), "EVOLUTION!");
                badge_col = kGold;
            } else if (ch.target_level == kBanquetUpgradeLevel) {
                std::snprintf(badge, sizeof(badge), "BONUS");
                badge_col = kGreen;
            } else if (ch.is_new) {
                std::snprintf(badge, sizeof(badge), "NEW!");
                badge_col = kGreen;
            } else {
                std::snprintf(badge, sizeof(badge), "LV %u", ch.target_level);
                badge_col = kCyan;
            }
            wope::ui::draw_shadowed_text(renderer, {228.0F, cy + 8.0F}, badge, badge_col, kShadow,
                                         1);

            // Detail text + synergy hint for weapons/passives.
            wope::ui::draw_shadowed_text(renderer, {76.0F, cy + 20.0F}, ch.detail, kMuted, kShadow,
                                         1);
            if (ch.is_weapon && !ch.is_evolution && ch.target_level <= kMaxWeaponLevel) {
                const auto& syn = passive_meta(weapon_meta(ch.weapon).synergy_passive);
                std::string syn_str = std::string("EVO PAIR: ") + std::string(syn.name);
                wope::ui::draw_shadowed_text(renderer, {76.0F, cy + 30.0F}, syn_str,
                                             Color{174U, 146U, 96U, 255U}, kShadow, 1);
            } else if (ch.is_evolution) {
                wope::ui::draw_shadowed_text(renderer, {76.0F, cy + 30.0F},
                                             "SYNERGY AWAKENED - MAX POWER!", kCrimson, kShadow, 1);
            }
        }

        wope::ui::draw_centered_shadowed_text(
            renderer, 160.0F, 202.0F, "UP/DOWN OR 1-3 TO PICK   ENTER/SPACE TO CONFIRM", kMuted,
            kShadow, 1);
        return;
    }

    // 6. PAUSE OVERLAY
    if (gs.phase == GamePhase::Paused) {
        wope::ui::draw_panel(renderer, RectF{46.0F, 42.0F, 228.0F, 156.0F}, kPanelBg, kCyan);
        wope::ui::draw_centered_shadowed_text(renderer, 160.0F, 52.0F, "PAUSED", kCyan, kShadow, 2);

        const auto stats = sim.compute_player_stats();
        char s1[64]{};
        std::snprintf(s1, sizeof(s1), "MIGHT: %d%%   HASTE: %d%%",
                      static_cast<int>(std::round(stats.might_mult * 100.0F)),
                      static_cast<int>(std::round((1.0F / stats.cooldown_mult) * 100.0F)));
        wope::ui::draw_centered_shadowed_text(renderer, 160.0F, 76.0F, s1, kWhite, kShadow, 1);

        char s2[64]{};
        std::snprintf(s2, sizeof(s2), "SPEED: %d   ARMOR: %d   BONUS PROJ: +%u",
                      static_cast<int>(std::round(stats.move_speed)),
                      static_cast<int>(std::round(stats.armor)), stats.bonus_amount);
        wope::ui::draw_centered_shadowed_text(renderer, 160.0F, 88.0F, s2, kMuted, kShadow, 1);

        // Owned weapons list
        wope::f32 wy = 104.0F;
        for (wope::u32 i = 0U; i < static_cast<wope::u32>(WeaponType::Count); ++i) {
            const wope::u8 lv = inv.weapon_levels[i];
            if (lv == 0U) {
                continue;
            }
            const auto wt = static_cast<WeaponType>(i);
            const auto& wm = weapon_meta(wt);
            const bool evo = lv >= kEvolvedWeaponLevel;
            char line[64]{};
            std::snprintf(line, sizeof(line), "%.*s %s  DMG:%llu",
                          static_cast<int>((evo ? wm.evolved_name : wm.name).size()),
                          (evo ? wm.evolved_name : wm.name).data(),
                          evo ? "[EVO]" : ("LV" + std::to_string(lv)).c_str(),
                          static_cast<unsigned long long>(gs.weapon_damage[i]));
            wope::ui::draw_shadowed_text(renderer, {62.0F, wy}, line, evo ? kGold : kWhite, kShadow,
                                         1);
            wy += 10.0F;
        }

        wope::ui::draw_centered_shadowed_text(renderer, 160.0F, 174.0F,
                                              "P / ESC: RESUME   R: RESTART   Q: TITLE", kGold,
                                              kShadow, 1);
        return;
    }

    // 7. VICTORY / GAME OVER SUMMARY SCREEN
    if (gs.phase == GamePhase::Victory || gs.phase == GamePhase::GameOver) {
        const bool won = (gs.phase == GamePhase::Victory);
        const Color accent = won ? kGold : kCrimson;
        wope::ui::draw_panel(renderer, RectF{26.0F, 24.0F, 268.0F, 194.0F}, kPanelBg, accent);
        renderer.draw_rect_outline(RectF{28.0F, 26.0F, 264.0F, 190.0F},
                                   won ? Color{148U, 112U, 34U, 255U} : kCrimsonDark);

        wope::ui::draw_centered_shadowed_text(renderer, 160.0F, 34.0F,
                                              won ? "VICTORY!" : "YOU PERISHED", accent, kShadow,
                                              2);
        wope::ui::draw_centered_shadowed_text(
            renderer, 160.0F, 52.0F,
            won ? "LORD MALAKOR HAS FALLEN - DAWN BREAKS!" : "THE CRIMSON HORDE OVERWHELMED YOU",
            won ? kWhite : kMuted, kShadow, 1);

        char summary[80]{};
        std::snprintf(summary, sizeof(summary), "TIME: %s   LEVEL: %u   KILLS: %u",
                      format_time(gs.elapsed_sec).c_str(), p.level, gs.kill_count);
        wope::ui::draw_centered_shadowed_text(renderer, 160.0F, 68.0F, summary, kCyan, kShadow, 1);

        wope::ui::draw_shadowed_text(renderer, {42.0F, 84.0F}, "WEAPON DAMAGE REPORT:", kGold,
                                     kShadow, 1);

        wope::u64 max_dmg = 1ULL;
        for (wope::u64 d : gs.weapon_damage) {
            max_dmg = std::max(max_dmg, d);
        }

        wope::f32 row_y = 96.0F;
        for (wope::u32 i = 0U; i < static_cast<wope::u32>(WeaponType::Count); ++i) {
            const wope::u8 lv = inv.weapon_levels[i];
            if (lv == 0U && gs.weapon_damage[i] == 0ULL) {
                continue;
            }
            const auto wt = static_cast<WeaponType>(i);
            const auto& wm = weapon_meta(wt);
            const bool evo = lv >= kEvolvedWeaponLevel;
            draw_icon(renderer, textures.icons, i, 42.0F, row_y, 12.0F);
            const std::string_view wname = evo ? wm.evolved_name : wm.name;
            wope::ui::draw_shadowed_text(renderer, {58.0F, row_y + 3.0F}, wname,
                                         evo ? kGold : kWhite, kShadow, 1);

            const wope::f32 ratio =
                static_cast<wope::f32>(gs.weapon_damage[i]) / static_cast<wope::f32>(max_dmg);
            wope::ui::draw_progress_bar(renderer, RectF{146.0F, row_y + 2.0F, 86.0F, 7.0F}, ratio,
                                        wm.accent_color, Color{24U, 22U, 36U, 255U}, kPanelBorder);
            char dbuf[24]{};
            std::snprintf(dbuf, sizeof(dbuf), "%llu",
                          static_cast<unsigned long long>(gs.weapon_damage[i]));
            wope::ui::draw_shadowed_text(renderer, {238.0F, row_y + 3.0F}, dbuf, kWhite, kShadow,
                                         1);
            row_y += 15.0F;
        }

        wope::ui::draw_centered_shadowed_text(renderer, 160.0F, 196.0F,
                                              "ENTER / R: PLAY AGAIN     ESC: HERO SELECT",
                                              won ? kGold : kWhite, kShadow, 1);
    }
}

}  // namespace crimson_survivor
