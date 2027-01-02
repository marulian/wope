#include "fpc_render.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <string>
#include <string_view>
#include <vector>

#include "fpc_components.hpp"
#include "wope/renderer/bitmap_font.hpp"
#include "wope/renderer/effects.hpp"
#include "wope/renderer/renderer.hpp"
#include "wope/renderer/ui.hpp"
#include "wope/renderer/weather_fx.hpp"

namespace florida_phone_call {

namespace {

using wope::Color;
using wope::FlipMode;
using wope::RectF;
using wope::Vec2;
using wope::components::WorldCanvasFrame;

constexpr Color kBossBarBg{26U, 10U, 26U, 255U};
constexpr Color kComboBg{34U, 12U, 42U, 255U};
constexpr Color kDarkOutline{8U, 6U, 16U, 255U};
constexpr Color kPanelAlt{30U, 16U, 52U, 255U};
constexpr Color kPanelBorderDim{88U, 44U, 118U, 255U};
constexpr Color kSteelLight{192U, 200U, 218U, 255U};
constexpr Color kSteelDark{74U, 78U, 96U, 255U};
constexpr Color kBatLight{224U, 168U, 104U, 255U};
constexpr Color kRpgOlive{86U, 114U, 68U, 255U};

[[nodiscard]] std::string format_time_mmss(wope::f32 seconds) {
    const wope::u32 total = static_cast<wope::u32>(std::max(0.0F, seconds));
    const wope::u32 mins = total / 60U;
    const wope::u32 secs = total % 60U;
    char buf[16]{};
    std::snprintf(buf, sizeof(buf), "%02u:%02u", static_cast<unsigned>(mins),
                  static_cast<unsigned>(secs));
    return std::string(buf);
}

[[nodiscard]] ActorRow archetype_to_actor_row(EnemyArchetype archetype) noexcept {
    switch (archetype) {
        case EnemyArchetype::PistolMobster:
            return ActorRow::PistolMobster;
        case EnemyArchetype::ShotgunEnforcer:
            return ActorRow::ShotgunEnforcer;
        case EnemyArchetype::BatThug:
        case EnemyArchetype::RocketBoss:
        case EnemyArchetype::Count:
        default:
            return ActorRow::BatThug;
    }
}

void draw_thick_line(wope::Renderer& renderer, Vec2 a, Vec2 b, Color color) {
    renderer.draw_line(a, b, color);
    const Vec2 d = b - a;
    if (std::abs(d.x) >= std::abs(d.y)) {
        renderer.draw_line(Vec2{a.x, a.y + 1.0F}, Vec2{b.x, b.y + 1.0F}, color);
    } else {
        renderer.draw_line(Vec2{a.x + 1.0F, a.y}, Vec2{b.x + 1.0F, b.y}, color);
    }
}

void draw_weapon_in_hands(wope::Renderer& renderer, Vec2 actor_canvas_center, Vec2 aim_dir,
                          WeaponType weapon, wope::f32 attack_anim_timer, wope::f32 swing_side,
                          bool is_boss) {
    const Vec2 dir = wope::normalized_or(aim_dir, Vec2{1.0F, 0.0F});
    const Vec2 perp{-dir.y, dir.x};
    const wope::f32 base_angle = std::atan2(dir.y, dir.x);

    if (is_boss || weapon == WeaponType::BossRocketLauncher) {
        const Vec2 shoulder = actor_canvas_center + perp * 4.0F - dir * 5.0F;
        const Vec2 muzzle = shoulder + dir * 18.0F;
        const Vec2 mid = shoulder + dir * 13.0F;
        draw_thick_line(renderer, shoulder - perp * 1.0F, muzzle - perp * 1.0F, kDarkOutline);
        draw_thick_line(renderer, shoulder + perp * 1.0F, muzzle + perp * 1.0F, kDarkOutline);
        draw_thick_line(renderer, shoulder, mid, kRpgOlive);
        draw_thick_line(renderer, mid, muzzle, palette::kDangerRed);
        renderer.draw_rect_filled(RectF{muzzle.x - 1.0F, muzzle.y - 1.0F, 3.0F, 3.0F},
                                  palette::kAcidYellow);
        return;
    }

    switch (weapon) {
        case WeaponType::Unarmed: {
            const wope::f32 punch =
                (attack_anim_timer > 0.0F) ? (5.0F * std::min(1.0F, attack_anim_timer * 8.0F)) : 0.0F;
            const Vec2 fist = actor_canvas_center + dir * (6.0F + punch) + perp * (swing_side * 2.5F);
            renderer.draw_rect_filled(RectF{fist.x - 1.0F, fist.y - 1.0F, 3.0F, 3.0F},
                                      palette::kWarmCream);
            renderer.draw_point(fist, palette::kNeonPink);
            break;
        }

        case WeaponType::Bat: {
            wope::f32 swing_offset = swing_side * 0.65F;
            if (attack_anim_timer > 0.0F) {
                const wope::f32 t = std::clamp(attack_anim_timer / 0.16F, 0.0F, 1.0F);
                swing_offset = swing_side * (-1.15F + 2.30F * t);
            }
            const Vec2 bat_dir = wope::angle_to_vec2(base_angle + swing_offset);
            const Vec2 handle = actor_canvas_center + dir * 3.0F + perp * (swing_side * 2.0F);
            const Vec2 tip = handle + bat_dir * 12.0F;
            renderer.draw_line(handle + Vec2{0.0F, 1.0F}, tip + Vec2{0.0F, 1.0F}, kDarkOutline);
            draw_thick_line(renderer, handle, tip, palette::kWoodBrown);
            renderer.draw_line(handle + bat_dir * 5.0F, tip, kBatLight);
            renderer.draw_point(tip, palette::kSunsetOrange);
            break;
        }

        case WeaponType::Pistol: {
            const wope::f32 recoil = (attack_anim_timer > 0.0F) ? -2.0F : 0.0F;
            const Vec2 grip = actor_canvas_center + dir * (4.0F + recoil) + perp * 2.0F;
            const Vec2 muzzle = grip + dir * 7.0F;
            draw_thick_line(renderer, grip, muzzle, kSteelDark);
            renderer.draw_line(grip, muzzle, kSteelLight);
            renderer.draw_point(muzzle, palette::kNeonCyan);
            break;
        }

        case WeaponType::Shotgun: {
            const wope::f32 recoil = (attack_anim_timer > 0.0F) ? -3.0F : 0.0F;
            const Vec2 stock = actor_canvas_center + dir * (2.0F + recoil) + perp * 2.5F;
            const Vec2 pump = stock + dir * 5.0F;
            const Vec2 muzzle = stock + dir * 11.0F;
            draw_thick_line(renderer, stock, muzzle, kDarkOutline);
            renderer.draw_line(stock, pump, palette::kWoodBrown);
            draw_thick_line(renderer, pump, muzzle, kSteelLight);
            renderer.draw_point(muzzle, palette::kNeonPink);
            break;
        }

        case WeaponType::Grenade: {
            const Vec2 hand = actor_canvas_center + dir * 6.0F + perp * 2.0F;
            renderer.draw_rect_filled(RectF{hand.x - 1.0F, hand.y - 1.0F, 3.0F, 3.0F},
                                      palette::kPalmTeal);
            renderer.draw_point(Vec2{hand.x, hand.y - 1.0F}, palette::kAcidYellow);
            break;
        }

        case WeaponType::BossRocketLauncher:
        case WeaponType::Count:
        default:
            break;
    }
}

void draw_neon_corner_brackets(wope::Renderer& renderer, Vec2 center, wope::f32 half_size,
                               wope::f32 arm_len, Color color) {
    const wope::f32 x0 = std::round(center.x - half_size);
    const wope::f32 y0 = std::round(center.y - half_size);
    const wope::f32 x1 = std::round(center.x + half_size);
    const wope::f32 y1 = std::round(center.y + half_size);

    // Top-left
    renderer.draw_line(Vec2{x0, y0}, Vec2{x0 + arm_len, y0}, color);
    renderer.draw_line(Vec2{x0, y0}, Vec2{x0, y0 + arm_len}, color);
    // Top-right
    renderer.draw_line(Vec2{x1, y0}, Vec2{x1 - arm_len, y0}, color);
    renderer.draw_line(Vec2{x1, y0}, Vec2{x1, y0 + arm_len}, color);
    // Bottom-left
    renderer.draw_line(Vec2{x0, y1}, Vec2{x0 + arm_len, y1}, color);
    renderer.draw_line(Vec2{x0, y1}, Vec2{x0, y1 - arm_len}, color);
    // Bottom-right
    renderer.draw_line(Vec2{x1, y1}, Vec2{x1 - arm_len, y1}, color);
    renderer.draw_line(Vec2{x1, y1}, Vec2{x1, y1 - arm_len}, color);
}

void draw_slanted_neon_title(wope::Renderer& renderer, wope::f32 center_x, wope::f32 y,
                             std::string_view text, Color main_color, Color accent_shadow,
                             wope::i32 scale) {
    const Vec2 size = wope::measure_pixel_text(text, scale);
    const wope::f32 x = std::floor(center_x - size.x * 0.5F);
    // Retro double-offset 80s neon drop shadow.
    wope::draw_pixel_text(renderer, Vec2{x + 2.0F, y + 2.0F}, text, palette::kShadowInk, scale);
    wope::draw_pixel_text(renderer, Vec2{x + 1.0F, y + 1.0F}, text, accent_shadow, scale);
    wope::draw_pixel_text(renderer, Vec2{x, y}, text, main_color, scale);
}

void draw_synthwave_backdrop(wope::Renderer& renderer, const RectF& area, wope::f32 ui_clock_sec) {
    // Deep violet night sky gradient in horizontal bands (cutout-safe opaque strips).
    const wope::f32 horizon_y = area.y + area.h * 0.56F;
    renderer.draw_rect_filled(area, palette::kMidnightBg);
    renderer.draw_rect_filled(RectF{area.x, area.y + 18.0F, area.w, horizon_y - area.y - 18.0F},
                              palette::kDeepViolet);
    renderer.draw_rect_filled(RectF{area.x, horizon_y - 26.0F, area.w, 26.0F},
                              Color{48U, 14U, 66U, 255U});

    // Sliced 80s Miami sunset sun centered above horizon.
    const Vec2 sun_center{area.x + area.w * 0.5F, horizon_y - 18.0F};
    renderer.draw_circle_filled(sun_center, 24, palette::kSunsetOrange);
    renderer.draw_circle_filled(Vec2{sun_center.x, sun_center.y - 6.0F}, 19, palette::kAcidYellow);
    for (wope::i32 slice = 0; slice < 5; ++slice) {
        const wope::f32 sy = sun_center.y + 2.0F + static_cast<wope::f32>(slice) * 4.0F;
        const wope::f32 sh = 1.0F + static_cast<wope::f32>(slice) * 0.35F;
        renderer.draw_rect_filled(RectF{sun_center.x - 26.0F, sy, 52.0F, sh},
                                  Color{48U, 14U, 66U, 255U});
    }

    // Horizon neon bar.
    renderer.draw_rect_filled(RectF{area.x, horizon_y, area.w, area.y + area.h - horizon_y},
                              palette::kPanelBg);
    renderer.draw_line(Vec2{area.x, horizon_y}, Vec2{area.x + area.w, horizon_y},
                       palette::kNeonPink);

    // Perspective scrolling synthwave grid below horizon.
    const wope::f32 grid_h = area.y + area.h - horizon_y;
    const wope::f32 scroll = std::fmod(ui_clock_sec * 0.75F, 1.0F);
    for (wope::i32 i = 0; i < 8; ++i) {
        const wope::f32 t = (static_cast<wope::f32>(i) + scroll) / 8.0F;
        const wope::f32 gy = std::floor(horizon_y + (t * t) * grid_h);
        if (gy > horizon_y && gy < area.y + area.h) {
            renderer.draw_line(Vec2{area.x, gy}, Vec2{area.x + area.w, gy},
                               Color{74U, 24U, 108U, 255U});
        }
    }
    const wope::f32 vanish_x = area.x + area.w * 0.5F;
    for (wope::i32 i = -6; i <= 6; ++i) {
        const wope::f32 bottom_x = vanish_x + static_cast<wope::f32>(i) * 44.0F;
        renderer.draw_line(Vec2{vanish_x, horizon_y}, Vec2{bottom_x, area.y + area.h},
                           Color{62U, 20U, 96U, 255U});
    }
}

void draw_ui_icon(wope::Renderer& renderer, wope::TextureHandle icons_tex, UiIconId id,
                  wope::f32 x, wope::f32 y, wope::f32 size = 12.0F) {
    if (!icons_tex.valid()) {
        return;
    }
    renderer.draw_texture(icons_tex, ui_icon_source_rect(id), RectF{x, y, size, size});
}

void draw_exit_chevron(wope::Renderer& renderer, Vec2 origin, Vec2 dir, Color primary,
                       Color accent) {
    const Vec2 d = wope::normalized_or(dir, Vec2{1.0F, 0.0F});
    const Vec2 p{-d.y, d.x};
    const Vec2 tip = origin + d * 6.0F;
    const Vec2 left = origin - d * 3.0F + p * 5.0F;
    const Vec2 right = origin - d * 3.0F - p * 5.0F;
    draw_thick_line(renderer, left, tip, kDarkOutline);
    draw_thick_line(renderer, right, tip, kDarkOutline);
    renderer.draw_line(left, tip, primary);
    renderer.draw_line(right, tip, primary);
    renderer.draw_line(origin - d * 1.0F, tip, accent);
}

}  // namespace

bool FpcRenderer::initialize(wope::Renderer& renderer) {
    const bool canvases_ok = canvases_.initialize(
        renderer,
        wope::PixelCanvasStackConfig{
            .world_width = kWorldCanvasWidth,
            .world_height = kWorldCanvasHeight,
            .hud_width = kScreenWidth,
            .hud_height = kHudHeight,
            .ui_width = kScreenWidth,
            .ui_height = kScreenHeight,
            .screen_width = kScreenWidth,
            .screen_height = kScreenHeight,
            .world_scale_mode = wope::ScaleMode::PixelArt,
            .hud_scale_mode = wope::ScaleMode::PixelArt,
            .ui_scale_mode = wope::ScaleMode::Nearest,
            .screen_scale_mode = wope::ScaleMode::PixelArt,
        });
    atlas_ = create_art_atlas(renderer);
    return canvases_ok && atlas_.valid();
}

void FpcRenderer::shutdown(wope::Renderer& renderer) noexcept {
    destroy_art_atlas(renderer, atlas_);
    canvases_.shutdown(renderer);
}

void FpcRenderer::render_frame(wope::Renderer& renderer, const FpcSimulation& sim,
                               wope::f32 ui_clock_sec, const FpcRenderConfig& config) {
    const HudSnapshot hud = sim.hud_snapshot();
    const Vec2 viewport{static_cast<wope::f32>(kScreenWidth),
                        static_cast<wope::f32>(kPlayfieldHeight)};
    const wope::f32 zoom = std::clamp(config.camera_zoom, kMinCameraZoom, kMaxCameraZoom);
    const Vec2 cam_pos = sim.camera_position() + sim.camera_shake_offset();
    const WorldCanvasFrame frame =
        wope::components::compute_world_canvas_frame(cam_pos, viewport, zoom);

    // Pass 1: Unified 1:1 native pixel-grid world playfield canvas.
    if (canvases_.begin_world(renderer, palette::kMidnightBg)) {
        render_world_pass(renderer, sim, frame, ui_clock_sec, config.debug_overlay);
    }

    // Pass 2: Top 80s neon HUD telemetry strip (320x24).
    if (canvases_.begin_hud(renderer, palette::kPanelBg)) {
        render_hud_pass(renderer, hud, ui_clock_sec, config.muted);
    }

    // Pass 3: Cutout-only UI overlays (boss bar, phone call briefing, title, pause, dead, victory).
    if (canvases_.begin_ui(renderer, Color{0U, 0U, 0U, 0U})) {
        render_ui_overlay_pass(renderer, sim, hud, ui_clock_sec, config);
    }

    // Pass 4: Composite world + HUD + cutout UI onto native 320x240 screen canvas.
    if (canvases_.begin_screen(renderer, palette::kMidnightBg)) {
        canvases_.blit_world(renderer, frame.canvas_src,
                             RectF{0.0F, static_cast<wope::f32>(kHudHeight),
                                   static_cast<wope::f32>(kScreenWidth),
                                   static_cast<wope::f32>(kPlayfieldHeight)});
        canvases_.blit_hud(renderer, RectF{0.0F, 0.0F, static_cast<wope::f32>(kScreenWidth),
                                           static_cast<wope::f32>(kHudHeight)});
        canvases_.blit_ui(renderer, RectF{0.0F, 0.0F, static_cast<wope::f32>(kScreenWidth),
                                          static_cast<wope::f32>(kScreenHeight)});
    }

    // Pass 5: Letterboxed present to window.
    canvases_.present_letterboxed(renderer, palette::kLetterboxBg, false);
}

void FpcRenderer::render_world_pass(wope::Renderer& renderer, const FpcSimulation& sim,
                                    const WorldCanvasFrame& frame, wope::f32 ui_clock_sec,
                                    bool debug_overlay) const {
    draw_tilemap(renderer, sim.level(), frame, ui_clock_sec);
    draw_decals(renderer, sim.registry(), frame);
    draw_props_and_exit_car(renderer, sim, frame, ui_clock_sec);
    draw_doors(renderer, sim.registry(), frame);
    draw_ground_weapons(renderer, sim.registry(), frame, ui_clock_sec);
    draw_actors(renderer, sim, frame, ui_clock_sec);
    draw_combat_fx_and_ordnance(renderer, sim, frame, ui_clock_sec);
    draw_reticle(renderer, sim, frame, ui_clock_sec);

    if (debug_overlay) {
        const auto& reg = sim.registry();
        const Vec2 origin = frame.world_origin;
        const Vec2 canvas_sz{static_cast<wope::f32>(kWorldCanvasWidth),
                             static_cast<wope::f32>(kWorldCanvasHeight)};

        // Exit zone debug rectangle.
        const RectF& ez = sim.level().exit_zone_rect;
        const Vec2 ez_tl = wope::components::snap_to_canvas_grid(Vec2{ez.x, ez.y}, origin);
        renderer.draw_rect_outline(RectF{ez_tl.x, ez_tl.y, ez.w, ez.h}, palette::kPalmTeal);

        // Player collider.
        if (sim.player_entity() != entt::null && reg.valid(sim.player_entity()) &&
            reg.all_of<PositionComponent, CircleColliderComponent>(sim.player_entity())) {
            const auto& pos = reg.get<PositionComponent>(sim.player_entity());
            const auto& col = reg.get<CircleColliderComponent>(sim.player_entity());
            const Vec2 cp = wope::components::snap_to_canvas_grid(pos.pos, origin);
            renderer.draw_circle_outline(cp, static_cast<wope::i32>(std::round(col.radius)),
                                         palette::kNeonCyan);
        }

        // Enemy colliders + vision cones.
        auto eview = reg.view<const PositionComponent, const EnemyAIComponent,
                              const HealthComponent, const AimDirectionComponent>();
        for (const auto e : eview) {
            const auto& hp = eview.get<const HealthComponent>(e);
            if (!hp.alive) {
                continue;
            }
            const auto& pos = eview.get<const PositionComponent>(e);
            const auto& ai = eview.get<const EnemyAIComponent>(e);
            const auto& aim = eview.get<const AimDirectionComponent>(e);
            const Vec2 cp = wope::components::snap_to_canvas_grid(pos.pos, origin);
            if (!wope::components::is_visible_on_canvas(cp, Vec2{24.0F, 24.0F}, canvas_sz, 32.0F)) {
                continue;
            }
            const wope::f32 r = ai.is_boss ? kBossRadius : kEnemyRadius;
            renderer.draw_circle_outline(cp, static_cast<wope::i32>(std::round(r)),
                                         palette::kDangerRed);
            const Vec2 left_ray =
                wope::angle_to_vec2(aim.angle_rad - ai.vision_half_angle_rad) * 44.0F;
            const Vec2 right_ray =
                wope::angle_to_vec2(aim.angle_rad + ai.vision_half_angle_rad) * 44.0F;
            renderer.draw_line(cp, cp + left_ray, palette::kAcidYellow);
            renderer.draw_line(cp, cp + right_ray, palette::kAcidYellow);
        }
    }
}

void FpcRenderer::draw_tilemap(wope::Renderer& renderer, const LevelGrid& level,
                               const WorldCanvasFrame& frame, wope::f32 ui_clock_sec) const {
    if (level.width_tiles == 0U || level.height_tiles == 0U || level.tiles.empty()) {
        return;
    }

    const Vec2 origin = frame.world_origin;
    const wope::i32 min_tx =
        std::max<wope::i32>(0, static_cast<wope::i32>(std::floor(origin.x / kTileSizeF)) - 1);
    const wope::i32 min_ty =
        std::max<wope::i32>(0, static_cast<wope::i32>(std::floor(origin.y / kTileSizeF)) - 1);
    const wope::i32 max_tx = std::min<wope::i32>(
        static_cast<wope::i32>(level.width_tiles) - 1,
        static_cast<wope::i32>(
            std::floor((origin.x + static_cast<wope::f32>(kWorldCanvasWidth)) / kTileSizeF)) +
            1);
    const wope::i32 max_ty = std::min<wope::i32>(
        static_cast<wope::i32>(level.height_tiles) - 1,
        static_cast<wope::i32>(
            std::floor((origin.y + static_cast<wope::f32>(kWorldCanvasHeight)) / kTileSizeF)) +
            1);

    const wope::u32 beat_step = static_cast<wope::u32>(std::max(0.0F, ui_clock_sec * 3.4F));
    const wope::u32 glint_step = static_cast<wope::u32>(std::max(0.0F, ui_clock_sec * 5.0F));

    for (wope::i32 ty = min_ty; ty <= max_ty; ++ty) {
        for (wope::i32 tx = min_tx; tx <= max_tx; ++tx) {
            const TileType tile = level.tile_at(tx, ty);
            const wope::f32 dx = static_cast<wope::f32>(tx * static_cast<wope::i32>(kTileSize)) -
                                 origin.x;
            const wope::f32 dy = static_cast<wope::f32>(ty * static_cast<wope::i32>(kTileSize)) -
                                 origin.y;
            const RectF dst{dx, dy, kTileSizeF, kTileSizeF};

            if (atlas_.tileset.valid()) {
                renderer.draw_texture(atlas_.tileset, tile_source_rect(tile), dst);
            } else {
                renderer.draw_rect_filled(dst, palette::kConcreteDark);
            }

            // Neon club floor synthwave beat pulse.
            if (tile == TileType::FloorNeonTile) {
                const wope::u32 cell_hash =
                    static_cast<wope::u32>((tx + ty) & 3) + (beat_step & 3U);
                if ((cell_hash & 3U) == 0U) {
                    const bool pink = ((tx ^ ty) & 1) == 0;
                    const Color pulse = pink ? palette::kNeonPink : palette::kNeonCyan;
                    renderer.draw_rect_outline(RectF{dx + 1.0F, dy + 1.0F, 14.0F, 14.0F}, pulse);
                }
            } else if (tile == TileType::WallNeonTrim) {
                const bool alt = (((tx + ty) + static_cast<wope::i32>(beat_step)) & 1) == 0;
                const Color trim = alt ? palette::kNeonPink : palette::kNeonCyan;
                renderer.draw_rect_filled(RectF{dx, dy + 13.0F, kTileSizeF, 2.0F}, trim);
            } else if (tile == TileType::GlassWindow) {
                if (((static_cast<wope::u32>(tx * 3 + ty) + glint_step) % 11U) == 0U) {
                    renderer.draw_line(Vec2{dx + 3.0F, dy + 4.0F}, Vec2{dx + 11.0F, dy + 12.0F},
                                       palette::kWhite);
                }
            }
        }
    }
}

void FpcRenderer::draw_decals(wope::Renderer& renderer, const entt::registry& registry,
                              const WorldCanvasFrame& frame) const {
    const Vec2 origin = frame.world_origin;
    const Vec2 canvas_sz{static_cast<wope::f32>(kWorldCanvasWidth),
                         static_cast<wope::f32>(kWorldCanvasHeight)};

    struct DecalDrawItem {
        wope::i32 sort_order{0};
        Vec2 pos{};
        DecalComponent decal{};
    };

    std::vector<DecalDrawItem> items{};
    auto view = registry.view<const PositionComponent, const DecalComponent>();
    items.reserve(view.size_hint());
    for (const auto e : view) {
        const auto& pos = view.get<const PositionComponent>(e);
        const auto& dec = view.get<const DecalComponent>(e);
        const Vec2 cp = wope::components::snap_to_canvas_grid(pos.pos, origin);
        if (!wope::components::is_visible_on_canvas(cp - Vec2{12.0F, 12.0F}, Vec2{24.0F, 24.0F},
                                                    canvas_sz, 8.0F)) {
            continue;
        }
        items.push_back(DecalDrawItem{dec.sort_order, cp, dec});
    }

    std::sort(items.begin(), items.end(), [](const DecalDrawItem& a, const DecalDrawItem& b) {
        return a.sort_order < b.sort_order;
    });

    for (const auto& item : items) {
        const Vec2 cp = item.pos;
        const DecalComponent& dec = item.decal;
        const FlipMode flip =
            (dec.variant & 1U) != 0U
                ? FlipMode::Horizontal
                : ((dec.variant & 2U) != 0U ? FlipMode::Vertical : FlipMode::None);

        switch (dec.kind) {
            case DecalKind::ShellCasing: {
                renderer.draw_rect_filled(RectF{cp.x - 1.0F, cp.y, 2.0F, 1.0F},
                                          palette::kAcidYellow);
                renderer.draw_point(Vec2{cp.x + 1.0F, cp.y}, kDarkOutline);
                break;
            }
            case DecalKind::ShotgunShell: {
                renderer.draw_rect_filled(RectF{cp.x - 1.0F, cp.y, 2.0F, 1.0F},
                                          palette::kDangerRed);
                renderer.draw_point(Vec2{cp.x + 1.0F, cp.y}, palette::kAcidYellow);
                break;
            }
            case DecalKind::BloodPool: {
                if (atlas_.props.valid()) {
                    const PropSpriteId sid = (dec.variant & 1U) == 0U ? PropSpriteId::BloodPoolA
                                                                      : PropSpriteId::BloodPoolB;
                    renderer.draw_texture(atlas_.props, prop_source_rect(sid),
                                          RectF{cp.x - 8.0F, cp.y - 8.0F, 16.0F, 16.0F}, flip);
                } else {
                    renderer.draw_circle_filled(cp, 5, palette::kBloodDark);
                }
                break;
            }
            case DecalKind::BloodSplatter: {
                if (atlas_.props.valid()) {
                    renderer.draw_texture(atlas_.props,
                                          prop_source_rect(PropSpriteId::BloodSplatter),
                                          RectF{cp.x - 8.0F, cp.y - 8.0F, 16.0F, 16.0F}, flip);
                } else {
                    renderer.draw_circle_filled(cp, 3, palette::kBloodBright);
                }
                break;
            }
            case DecalKind::ScorchMark: {
                if (atlas_.props.valid()) {
                    const wope::f32 sz = dec.scale > 1.15F ? 24.0F : 16.0F;
                    const wope::f32 half = sz * 0.5F;
                    renderer.draw_texture(atlas_.props, prop_source_rect(PropSpriteId::ScorchMark),
                                          RectF{cp.x - half, cp.y - half, sz, sz}, flip);
                } else {
                    renderer.draw_circle_filled(cp, 7, palette::kShadowInk);
                }
                break;
            }
            case DecalKind::GlassShards: {
                if (atlas_.props.valid()) {
                    renderer.draw_texture(atlas_.props, prop_source_rect(PropSpriteId::GlassShards),
                                          RectF{cp.x - 8.0F, cp.y - 8.0F, 16.0F, 16.0F}, flip);
                } else {
                    renderer.draw_point(cp, palette::kGlassCyan);
                    renderer.draw_point(cp + Vec2{3.0F, -2.0F}, palette::kWhite);
                }
                break;
            }
            case DecalKind::CorpseBat:
            case DecalKind::CorpsePistol: {
                if (atlas_.props.valid()) {
                    renderer.draw_texture(atlas_.props,
                                          prop_source_rect(PropSpriteId::CorpseStandard),
                                          RectF{cp.x - 8.0F, cp.y - 8.0F, 16.0F, 16.0F}, flip);
                }
                break;
            }
            case DecalKind::CorpseShotgun: {
                if (atlas_.props.valid()) {
                    renderer.draw_texture(atlas_.props,
                                          prop_source_rect(PropSpriteId::CorpseEnforcer),
                                          RectF{cp.x - 8.0F, cp.y - 8.0F, 16.0F, 16.0F}, flip);
                }
                break;
            }
            case DecalKind::CorpseBoss: {
                if (atlas_.props.valid()) {
                    renderer.draw_texture(atlas_.props, prop_source_rect(PropSpriteId::CorpseBoss),
                                          RectF{cp.x - 12.0F, cp.y - 12.0F, 24.0F, 24.0F}, flip);
                }
                break;
            }
        }
    }
}

void FpcRenderer::draw_props_and_exit_car(wope::Renderer& renderer, const FpcSimulation& sim,
                                          const WorldCanvasFrame& frame,
                                          wope::f32 ui_clock_sec) const {
    const LevelGrid& level = sim.level();
    const Vec2 origin = frame.world_origin;
    const Vec2 canvas_sz{static_cast<wope::f32>(kWorldCanvasWidth),
                         static_cast<wope::f32>(kWorldCanvasHeight)};

    const bool pulse_fast = (static_cast<wope::i32>(ui_clock_sec * 8.0F) & 1) == 0;

    // Level props (phones, neon signs, palm trees, club tables, speakers, crates).
    for (const auto& prop : level.props) {
        if (prop.kind == PropMarkerKind::ExitCar) {
            continue;
        }
        const Vec2 world_center = level.tile_center(prop.tile_x, prop.tile_y);
        const Vec2 cp = wope::components::snap_to_canvas_grid(world_center, origin);
        if (!wope::components::is_visible_on_canvas(cp - Vec2{8.0F, 8.0F}, Vec2{16.0F, 16.0F},
                                                    canvas_sz, 16.0F)) {
            continue;
        }

        PropSpriteId sid = PropSpriteId::CrateProp;
        switch (prop.kind) {
            case PropMarkerKind::Phone:
                sid = PropSpriteId::PhoneBooth;
                break;
            case PropMarkerKind::NeonSign:
                sid = PropSpriteId::NeonSign;
                break;
            case PropMarkerKind::PalmTree:
                sid = PropSpriteId::PalmTree;
                break;
            case PropMarkerKind::ClubTable:
                sid = PropSpriteId::ClubTable;
                break;
            case PropMarkerKind::SpeakerStack:
                sid = PropSpriteId::SpeakerStack;
                break;
            case PropMarkerKind::CrateProp:
            case PropMarkerKind::ExitCar:
            default:
                sid = PropSpriteId::CrateProp;
                break;
        }

        // Ground shadow under solid props.
        if (prop.kind == PropMarkerKind::PalmTree || prop.kind == PropMarkerKind::ClubTable ||
            prop.kind == PropMarkerKind::CrateProp || prop.kind == PropMarkerKind::SpeakerStack) {
            renderer.draw_rect_filled(RectF{cp.x - 6.0F, cp.y + 4.0F, 13.0F, 4.0F},
                                      palette::kShadowInk);
        }

        if (atlas_.props.valid()) {
            renderer.draw_texture(atlas_.props, prop_source_rect(sid),
                                  RectF{cp.x - 8.0F, cp.y - 8.0F, 16.0F, 16.0F});
        }

        // Live 80s neon accents on special props.
        if (prop.kind == PropMarkerKind::NeonSign) {
            const bool flicker =
                ((static_cast<wope::i32>(ui_clock_sec * 11.0F) + prop.tile_x) % 7) != 0;
            if (flicker) {
                renderer.draw_rect_filled(RectF{cp.x - 6.0F, cp.y - 5.0F, 12.0F, 2.0F}, prop.accent);
            }
        } else if (prop.kind == PropMarkerKind::SpeakerStack && pulse_fast) {
            renderer.draw_rect_outline(RectF{cp.x - 4.0F, cp.y - 4.0F, 8.0F, 8.0F},
                                       palette::kNeonCyan);
        } else if (prop.kind == PropMarkerKind::Phone &&
                   sim.game_state() == GameState::PhoneBriefing) {
            wope::fx::draw_dashed_circle(renderer, cp, 11.0F,
                                         pulse_fast ? palette::kNeonPink : palette::kNeonCyan,
                                         ui_clock_sec * 4.0F, 14U);
        }
    }

    // Iconic 80s Miami getaway sports car (48x24).
    const Vec2 car_cp = wope::components::snap_to_canvas_grid(level.exit_car_pos, origin);
    if (wope::components::is_visible_on_canvas(car_cp - Vec2{24.0F, 12.0F}, Vec2{48.0F, 24.0F},
                                               canvas_sz, 24.0F)) {
        renderer.draw_rect_filled(RectF{car_cp.x - 23.0F, car_cp.y - 9.0F, 48.0F, 22.0F},
                                  palette::kShadowInk);
        if (atlas_.car.valid()) {
            renderer.draw_texture(
                atlas_.car,
                RectF{0.0F, 0.0F, static_cast<wope::f32>(kCarSpriteWidth),
                      static_cast<wope::f32>(kCarSpriteHeight)},
                RectF{car_cp.x - 24.0F, car_cp.y - 12.0F, static_cast<wope::f32>(kCarSpriteWidth),
                      static_cast<wope::f32>(kCarSpriteHeight)});
        } else {
            renderer.draw_rect_filled(RectF{car_cp.x - 22.0F, car_cp.y - 10.0F, 44.0F, 20.0F},
                                      palette::kWhite);
            renderer.draw_rect_outline(RectF{car_cp.x - 22.0F, car_cp.y - 10.0F, 44.0F, 20.0F},
                                       palette::kNeonPink);
        }

        // Headlights + rear tail lights.
        renderer.draw_rect_filled(RectF{car_cp.x + 23.0F, car_cp.y - 8.0F, 3.0F, 3.0F},
                                  palette::kNeonCyan);
        renderer.draw_rect_filled(RectF{car_cp.x + 23.0F, car_cp.y + 5.0F, 3.0F, 3.0F},
                                  palette::kNeonCyan);
        renderer.draw_rect_filled(RectF{car_cp.x - 25.0F, car_cp.y - 8.0F, 2.0F, 3.0F},
                                  palette::kDangerRed);
        renderer.draw_rect_filled(RectF{car_cp.x - 25.0F, car_cp.y + 5.0F, 2.0F, 3.0F},
                                  palette::kDangerRed);
    }

    // Pulsing exit beacon once all enemies on the stage are eliminated!
    if (sim.stage_enemies_cleared() && sim.game_state() == GameState::Playing) {
        const Color beacon_col = pulse_fast ? palette::kNeonCyan : palette::kNeonPink;
        const RectF& ez = level.exit_zone_rect;
        const Vec2 ez_tl = wope::components::snap_to_canvas_grid(Vec2{ez.x, ez.y}, origin);
        renderer.draw_rect_outline(RectF{ez_tl.x, ez_tl.y, ez.w, ez.h}, beacon_col);
        wope::fx::draw_dashed_circle(renderer, car_cp,
                                     26.0F + std::sin(ui_clock_sec * 7.0F) * 2.5F, beacon_col,
                                     ui_clock_sec * 2.6F, 24U);
        wope::ui::draw_centered_shadowed_text(renderer, car_cp.x, car_cp.y - 22.0F, "EXIT CAR",
                                              beacon_col, palette::kShadowInk, 1);
    }
}

void FpcRenderer::draw_doors(wope::Renderer& renderer, const entt::registry& registry,
                             const WorldCanvasFrame& frame) const {
    const Vec2 origin = frame.world_origin;
    const Vec2 canvas_sz{static_cast<wope::f32>(kWorldCanvasWidth),
                         static_cast<wope::f32>(kWorldCanvasHeight)};

    auto view = registry.view<const PositionComponent, const DoorEntityComponent>();
    for (const auto e : view) {
        const auto& door = view.get<const DoorEntityComponent>(e);
        if (door.blown_off) {
            continue;
        }
        const auto& pos = view.get<const PositionComponent>(e);
        const Vec2 center_cp = wope::components::snap_to_canvas_grid(pos.pos, origin);
        if (!wope::components::is_visible_on_canvas(center_cp - Vec2{16.0F, 16.0F},
                                                    Vec2{32.0F, 32.0F}, canvas_sz, 16.0F)) {
            continue;
        }

        const bool nearly_closed = (!door.is_open && std::abs(door.hinge_angle) < 0.06F);
        if (nearly_closed && atlas_.props.valid()) {
            const PropSpriteId sid =
                door.horizontal ? PropSpriteId::DoorClosedH : PropSpriteId::DoorClosedV;
            renderer.draw_texture(atlas_.props, prop_source_rect(sid),
                                  RectF{center_cp.x - 8.0F, center_cp.y - 8.0F, 16.0F, 16.0F});
            if (door.locked) {
                renderer.draw_rect_filled(RectF{center_cp.x - 2.0F, center_cp.y - 2.0F, 4.0F, 4.0F},
                                          palette::kDangerRed);
            }
            continue;
        }

        // Swinging door leaf rotated around its hinge point.
        const Vec2 hinge_cp = wope::components::snap_to_canvas_grid(door.hinge_world_pos, origin);
        const wope::f32 base_angle = door.horizontal ? 0.0F : (wope::kPi * 0.5F);
        const Vec2 leaf_dir = wope::angle_to_vec2(base_angle + door.hinge_angle);
        const Vec2 perp{-leaf_dir.y, leaf_dir.x};
        const Vec2 tip_cp = hinge_cp + leaf_dir * door.door_length;

        // Thick 3px wooden slab with shadow outline, brass handle, and cyan hinge pin.
        renderer.draw_line(hinge_cp + perp * 2.0F, tip_cp + perp * 2.0F, kDarkOutline);
        renderer.draw_line(hinge_cp - perp * 2.0F, tip_cp - perp * 2.0F, kDarkOutline);
        renderer.draw_line(hinge_cp + perp, tip_cp + perp, palette::kWoodBrown);
        renderer.draw_line(hinge_cp - perp, tip_cp - perp, palette::kWoodBrown);
        renderer.draw_line(hinge_cp, tip_cp, kBatLight);

        renderer.draw_rect_filled(RectF{hinge_cp.x - 1.0F, hinge_cp.y - 1.0F, 3.0F, 3.0F},
                                  palette::kNeonCyan);
        const Vec2 knob = hinge_cp + leaf_dir * (door.door_length - 3.0F);
        renderer.draw_rect_filled(RectF{knob.x - 1.0F, knob.y - 1.0F, 2.0F, 2.0F},
                                  door.locked ? palette::kDangerRed : palette::kAcidYellow);
    }
}

void FpcRenderer::draw_ground_weapons(wope::Renderer& renderer, const entt::registry& registry,
                                      const WorldCanvasFrame& frame, wope::f32 ui_clock_sec) const {
    const Vec2 origin = frame.world_origin;
    const Vec2 canvas_sz{static_cast<wope::f32>(kWorldCanvasWidth),
                         static_cast<wope::f32>(kWorldCanvasHeight)};

    auto view = registry.view<const PositionComponent, const GroundWeaponComponent>();
    for (const auto e : view) {
        const auto& pos = view.get<const PositionComponent>(e);
        const auto& gw = view.get<const GroundWeaponComponent>(e);
        const Vec2 cp = wope::components::snap_to_canvas_grid(pos.pos, origin);
        if (!wope::components::is_visible_on_canvas(cp - Vec2{8.0F, 8.0F}, Vec2{16.0F, 16.0F},
                                                    canvas_sz, 12.0F)) {
            continue;
        }

        const PropSpriteId sid = gw.is_grenade_pickup ? PropSpriteId::WeaponGrenade
                                                      : weapon_to_prop_sprite(gw.weapon);
        const Color accent =
            gw.is_grenade_pickup ? palette::kAcidYellow : weapon_spec(gw.weapon).accent_color;

        if (gw.thrown_active) {
            // Spinning thrown weapon with neon motion trail ring!
            const wope::u32 spin_phase =
                static_cast<wope::u32>(std::abs(gw.spin_angle) * 2.5F) & 3U;
            const FlipMode flip = (spin_phase == 1U)
                                      ? FlipMode::Horizontal
                                      : ((spin_phase == 2U) ? FlipMode::Vertical : FlipMode::None);
            wope::fx::draw_dashed_circle(renderer, cp, 7.0F, palette::kWhite, gw.spin_angle, 10U);
            if (atlas_.props.valid()) {
                renderer.draw_texture(atlas_.props, prop_source_rect(sid),
                                      RectF{cp.x - 8.0F, cp.y - 8.0F, 16.0F, 16.0F}, flip);
            } else {
                renderer.draw_rect_filled(RectF{cp.x - 3.0F, cp.y - 3.0F, 6.0F, 6.0F}, accent);
            }
            continue;
        }

        // Stationary pickup: pulsing neon highlight circle + subtle bob.
        const wope::f32 bob = std::round(std::sin(ui_clock_sec * 4.5F + gw.bob_phase));
        const bool flash = (static_cast<wope::i32>(ui_clock_sec * 5.0F + gw.bob_phase) & 1) == 0;
        renderer.draw_rect_filled(RectF{cp.x - 5.0F, cp.y + 4.0F, 10.0F, 2.0F}, palette::kShadowInk);
        if (flash) {
            wope::fx::draw_dashed_circle(renderer, cp, 8.0F, accent, ui_clock_sec * 1.6F, 12U);
        }
        if (atlas_.props.valid()) {
            renderer.draw_texture(atlas_.props, prop_source_rect(sid),
                                  RectF{cp.x - 8.0F, cp.y - 8.0F + bob, 16.0F, 16.0F});
        } else {
            renderer.draw_rect_filled(RectF{cp.x - 4.0F, cp.y - 2.0F + bob, 8.0F, 4.0F}, accent);
        }
    }
}

void FpcRenderer::draw_actors(wope::Renderer& renderer, const FpcSimulation& sim,
                              const WorldCanvasFrame& frame, wope::f32 ui_clock_sec) const {
    const auto& reg = sim.registry();
    const Vec2 origin = frame.world_origin;
    const Vec2 canvas_sz{static_cast<wope::f32>(kWorldCanvasWidth),
                         static_cast<wope::f32>(kWorldCanvasHeight)};

    entt::entity lock_target = entt::null;
    if (sim.player_entity() != entt::null && reg.valid(sim.player_entity()) &&
        reg.all_of<PlayerStateComponent>(sim.player_entity())) {
        lock_target = reg.get<PlayerStateComponent>(sim.player_entity()).lock_on_target;
    }

    struct ActorDrawEntry {
        wope::f32 sort_y{0.0F};
        entt::entity entity{entt::null};
        bool is_player{false};
        bool is_boss{false};
    };

    std::vector<ActorDrawEntry> draw_list{};
    draw_list.reserve(32U);

    // Collect alive enemies & boss.
    auto eview = reg.view<const PositionComponent, const EnemyAIComponent, const HealthComponent>();
    for (const auto e : eview) {
        const auto& hp = eview.get<const HealthComponent>(e);
        if (!hp.alive) {
            continue;
        }
        const auto& pos = eview.get<const PositionComponent>(e);
        const auto& ai = eview.get<const EnemyAIComponent>(e);
        draw_list.push_back(ActorDrawEntry{pos.pos.y, e, false, ai.is_boss});
    }

    // Collect player.
    if (sim.player_entity() != entt::null && reg.valid(sim.player_entity()) &&
        reg.all_of<PositionComponent, HealthComponent>(sim.player_entity())) {
        const auto& ppos = reg.get<PositionComponent>(sim.player_entity());
        draw_list.push_back(ActorDrawEntry{ppos.pos.y, sim.player_entity(), true, false});
    }

    std::sort(draw_list.begin(), draw_list.end(),
              [](const ActorDrawEntry& a, const ActorDrawEntry& b) { return a.sort_y < b.sort_y; });

    for (const auto& entry : draw_list) {
        const auto& pos = reg.get<PositionComponent>(entry.entity);
        const auto& hp = reg.get<HealthComponent>(entry.entity);
        const Vec2 cp = wope::components::snap_to_canvas_grid(pos.pos, origin);
        const wope::f32 bound = entry.is_boss ? 28.0F : 18.0F;
        if (!wope::components::is_visible_on_canvas(cp - Vec2{bound * 0.5F, bound * 0.5F},
                                                    Vec2{bound, bound}, canvas_sz, 20.0F)) {
            continue;
        }

        const Vec2 aim_dir = reg.all_of<AimDirectionComponent>(entry.entity)
                                 ? reg.get<AimDirectionComponent>(entry.entity).dir
                                 : Vec2{1.0F, 0.0F};
        const FlipMode flip = (aim_dir.x < -0.15F) ? FlipMode::Horizontal : FlipMode::None;

        if (entry.is_boss) {
            const bool has_boss = reg.all_of<BossAIComponent>(entry.entity);
            const BossAIComponent* boss =
                has_boss ? &reg.get<BossAIComponent>(entry.entity) : nullptr;
            const BossPhase phase = boss != nullptr ? boss->phase : BossPhase::Phase1;
            const bool enraged = (phase != BossPhase::Phase1);

            // Menacing neon boss floor aura.
            const wope::f32 aura_r = 14.0F + static_cast<wope::f32>(phase) * 2.0F +
                                     std::sin(ui_clock_sec * 6.0F) * 1.5F;
            const Color aura_col = (phase == BossPhase::Phase3) ? palette::kDangerRed
                                                                : palette::kNeonPink;
            wope::fx::draw_dashed_circle(renderer, cp, aura_r, aura_col,
                                         ui_clock_sec * (1.8F + static_cast<wope::f32>(phase)), 20U);

            // Ground shadow.
            renderer.draw_rect_filled(RectF{cp.x - 9.0F, cp.y + 7.0F, 18.0F, 4.0F},
                                      palette::kShadowInk);

            // Boss animation frame (0=idle, 1=walk, 2=aim, 3=fire).
            wope::u32 bframe = 0U;
            if (boss != nullptr) {
                if (boss->pattern == BossAttackPattern::FireRocket ||
                    boss->pattern == BossAttackPattern::BarrageFire) {
                    bframe = 3U;
                } else if (boss->pattern == BossAttackPattern::AimRocket ||
                           boss->pattern == BossAttackPattern::BarrageTelegraph) {
                    bframe = 2U;
                } else {
                    bframe = static_cast<wope::u32>(ui_clock_sec * 5.0F) & 1U;
                }
            }

            if (atlas_.boss.valid()) {
                renderer.draw_texture(atlas_.boss, boss_source_rect(bframe, enraged),
                                      RectF{cp.x - 12.0F, cp.y - 12.0F, 24.0F, 24.0F}, flip);
            } else {
                renderer.draw_circle_filled(cp, 10, palette::kDangerRed);
            }

            // Heavy shoulder-mounted RPG-87 launcher along aim direction.
            draw_weapon_in_hands(renderer, cp, aim_dir, WeaponType::BossRocketLauncher, 0.0F, 1.0F,
                                 true);

            // Live boss laser sight when telegraphing a rocket or salvo!
            if (boss != nullptr && (boss->pattern == BossAttackPattern::AimRocket ||
                                    boss->pattern == BossAttackPattern::BarrageTelegraph)) {
                const Vec2 target_cp =
                    wope::components::snap_to_canvas_grid(boss->locked_target_pos, origin);
                const bool flash = (static_cast<wope::i32>(ui_clock_sec * 18.0F) & 1) == 0;
                const Color laser_col = flash ? palette::kDangerRed : palette::kAcidYellow;
                renderer.draw_line(cp + wope::normalized_or(aim_dir) * 12.0F, target_cp, laser_col);
                wope::fx::draw_dashed_circle(renderer, target_cp, 16.0F, laser_col,
                                             ui_clock_sec * 8.0F, 16U);
            }

            if (hp.hit_flash_timer > 0.0F) {
                renderer.draw_rect_outline(RectF{cp.x - 11.0F, cp.y - 11.0F, 22.0F, 22.0F},
                                           palette::kWhite);
            }
            if (entry.entity == lock_target) {
                draw_neon_corner_brackets(renderer, cp, 14.0F, 4.0F, palette::kNeonPink);
            }
            continue;
        }

        if (entry.is_player) {
            if (!hp.alive) {
                // Fallen player body on ground when dead.
                renderer.draw_circle_filled(cp, 6, palette::kBloodDark);
                renderer.draw_circle_filled(cp + Vec2{2.0F, -1.0F}, 4, palette::kBloodBright);
                if (atlas_.props.valid()) {
                    renderer.draw_texture(atlas_.props,
                                          prop_source_rect(PropSpriteId::CorpseStandard),
                                          RectF{cp.x - 8.0F, cp.y - 8.0F, 16.0F, 16.0F});
                }
                continue;
            }

            const auto* ps = reg.try_get<PlayerStateComponent>(entry.entity);
            const auto* ws = reg.try_get<WeaponSlotComponent>(entry.entity);
            const WeaponType wep = ws != nullptr ? ws->weapon : WeaponType::Bat;
            const wope::f32 atk_t = ws != nullptr ? ws->attack_anim_timer : 0.0F;
            const wope::f32 swing_s = ws != nullptr ? ws->swing_side : 1.0F;

            // Ground shadow.
            renderer.draw_rect_filled(RectF{cp.x - 5.0F, cp.y + 5.0F, 10.0F, 3.0F},
                                      palette::kShadowInk);

            wope::u32 frame_idx = 0U;
            if (atk_t > 0.0F) {
                frame_idx = 2U;
            } else if (ps != nullptr && ps->is_moving) {
                frame_idx = static_cast<wope::u32>(ps->walk_cycle * 6.0F) & 1U;
            }

            if (atlas_.actors.valid()) {
                renderer.draw_texture(atlas_.actors, actor_source_rect(ActorRow::Player, frame_idx),
                                      RectF{cp.x - 8.0F, cp.y - 8.0F, 16.0F, 16.0F}, flip);
            } else {
                renderer.draw_circle_filled(cp, 6, palette::kNeonCyan);
            }

            draw_weapon_in_hands(renderer, cp, aim_dir, wep, atk_t, swing_s, false);

            if (hp.hit_flash_timer > 0.0F) {
                renderer.draw_rect_outline(RectF{cp.x - 7.0F, cp.y - 7.0F, 14.0F, 14.0F},
                                           palette::kWhite);
            }
            continue;
        }

        // Standard enemy (BatThug / PistolMobster / ShotgunEnforcer).
        const auto& ai = reg.get<EnemyAIComponent>(entry.entity);
        const auto* ws = reg.try_get<WeaponSlotComponent>(entry.entity);
        const WeaponType wep = ws != nullptr ? ws->weapon : WeaponType::Bat;
        const wope::f32 atk_t = ws != nullptr ? ws->attack_anim_timer : 0.0F;
        const wope::f32 swing_s = ws != nullptr ? ws->swing_side : 1.0F;

        renderer.draw_rect_filled(RectF{cp.x - 5.0F, cp.y + 5.0F, 10.0F, 3.0F},
                                  palette::kShadowInk);

        wope::u32 eframe = 0U;
        if (ai.state == EnemyAIState::Stunned) {
            eframe = 3U;
        } else if (atk_t > 0.0F) {
            eframe = 2U;
        } else if (ai.state == EnemyAIState::Patrol || ai.state == EnemyAIState::Alert ||
                   ai.state == EnemyAIState::Investigate || ai.state == EnemyAIState::Attack) {
            eframe = static_cast<wope::u32>(ai.walk_cycle * 6.0F) & 1U;
        }

        if (atlas_.actors.valid()) {
            renderer.draw_texture(atlas_.actors,
                                  actor_source_rect(archetype_to_actor_row(ai.archetype), eframe),
                                  RectF{cp.x - 8.0F, cp.y - 8.0F, 16.0F, 16.0F}, flip);
        } else {
            renderer.draw_circle_filled(cp, 6, palette::kNeonPink);
        }

        if (ai.state != EnemyAIState::Stunned) {
            draw_weapon_in_hands(renderer, cp, aim_dir, wep, atk_t, swing_s, false);
        }

        // State cues: stunned stars, alert "!", investigate "?".
        if (ai.state == EnemyAIState::Stunned) {
            for (wope::u32 s = 0U; s < 3U; ++s) {
                const wope::f32 a =
                    ui_clock_sec * 6.5F + static_cast<wope::f32>(s) * (wope::kTwoPi / 3.0F);
                const Vec2 star{cp.x + std::cos(a) * 6.0F, cp.y - 8.0F + std::sin(a) * 2.5F};
                renderer.draw_rect_filled(RectF{star.x, star.y, 2.0F, 2.0F}, palette::kAcidYellow);
            }
        } else if (ai.state == EnemyAIState::Alert && ai.state_timer < 0.7F) {
            wope::ui::draw_centered_shadowed_text(renderer, cp.x, cp.y - 15.0F, "!",
                                                  palette::kDangerRed, palette::kShadowInk, 1);
        } else if (ai.state == EnemyAIState::Investigate) {
            wope::ui::draw_centered_shadowed_text(renderer, cp.x, cp.y - 15.0F, "?",
                                                  palette::kAcidYellow, palette::kShadowInk, 1);
        }

        if (hp.hit_flash_timer > 0.0F) {
            renderer.draw_rect_outline(RectF{cp.x - 7.0F, cp.y - 7.0F, 14.0F, 14.0F},
                                       palette::kWhite);
        }

        if (entry.entity == lock_target) {
            const bool blink = (static_cast<wope::i32>(ui_clock_sec * 10.0F) & 1) == 0;
            draw_neon_corner_brackets(renderer, cp, 9.0F, 3.0F,
                                      blink ? palette::kNeonPink : palette::kAcidYellow);
        }
    }
}

void FpcRenderer::draw_combat_fx_and_ordnance(wope::Renderer& renderer, const FpcSimulation& sim,
                                              const WorldCanvasFrame& frame,
                                              wope::f32 ui_clock_sec) const {
    const auto& reg = sim.registry();
    const Vec2 origin = frame.world_origin;
    const Vec2 canvas_sz{static_cast<wope::f32>(kWorldCanvasWidth),
                         static_cast<wope::f32>(kWorldCanvasHeight)};

    // 1. Boss Rocket Telegraphs (laser sight line + pulsing blast warning ring).
    for (const auto& tele : sim.rocket_telegraphs().items()) {
        const Vec2 s = wope::components::snap_to_canvas_grid(tele.start, origin);
        const Vec2 e = wope::components::snap_to_canvas_grid(tele.end, origin);
        const wope::f32 progress =
            1.0F - std::clamp(tele.life / std::max(0.001F, tele.max_life), 0.0F, 1.0F);
        const bool flash = (static_cast<wope::i32>(ui_clock_sec * 20.0F) & 1) == 0;
        const Color col = flash ? palette::kDangerRed : palette::kAcidYellow;
        renderer.draw_line(s, e, col);
        wope::fx::draw_dashed_circle(renderer, e, tele.lock_radius, col, ui_clock_sec * 7.0F, 18U);
        wope::fx::draw_pulse_ring(renderer, e, tele.lock_radius, progress, col, palette::kWhite);
    }

    // 2. Bat & Melee Swing Arcs.
    for (const auto& arc : sim.melee_arcs().items()) {
        const Vec2 c = wope::components::snap_to_canvas_grid(arc.origin, origin);
        const wope::f32 t = std::clamp(arc.life / std::max(0.001F, arc.max_life), 0.0F, 1.0F);
        const wope::f32 r = arc.range * (0.78F + 0.22F * t);
        const wope::i32 segs = arc.is_bat ? 10 : 6;
        const wope::f32 a0 = arc.aim_angle - arc.half_arc;
        const wope::f32 a1 = arc.aim_angle + arc.half_arc;

        Vec2 prev_outer = c + wope::angle_to_vec2(a0) * r;
        Vec2 prev_inner = c + wope::angle_to_vec2(a0) * (r * 0.68F);
        for (wope::i32 i = 1; i <= segs; ++i) {
            const wope::f32 u = static_cast<wope::f32>(i) / static_cast<wope::f32>(segs);
            const wope::f32 ang = a0 + (a1 - a0) * u;
            const Vec2 dir = wope::angle_to_vec2(ang);
            const Vec2 next_outer = c + dir * r;
            const Vec2 next_inner = c + dir * (r * 0.68F);
            renderer.draw_line(prev_outer, next_outer, palette::kWhite);
            renderer.draw_line(prev_inner, next_inner, arc.color);
            if (arc.is_bat && (i % 2 == 0)) {
                renderer.draw_line(next_inner, next_outer, arc.color);
            }
            prev_outer = next_outer;
            prev_inner = next_inner;
        }
    }

    // 3. Bullet & Pellet Tracers.
    for (const auto& tr : sim.tracers().items()) {
        const Vec2 s = wope::components::snap_to_canvas_grid(tr.start, origin);
        const Vec2 e = wope::components::snap_to_canvas_grid(tr.end, origin);
        renderer.draw_line(s, e, tr.color);
        renderer.draw_point(e, palette::kWhite);
    }

    // 4. Active Bullets / Pellets.
    auto pview =
        reg.view<const PositionComponent, const ProjectileComponent, const VelocityComponent>();
    for (const auto e : pview) {
        const auto& pos = pview.get<const PositionComponent>(e);
        const auto& proj = pview.get<const ProjectileComponent>(e);
        const auto& vel = pview.get<const VelocityComponent>(e);
        const Vec2 cp = wope::components::snap_to_canvas_grid(pos.pos, origin);
        if (!wope::components::is_visible_on_canvas(cp - Vec2{6.0F, 6.0F}, Vec2{12.0F, 12.0F},
                                                    canvas_sz, 12.0F)) {
            continue;
        }
        const Vec2 vdir = wope::normalized_or(vel.vel, Vec2{1.0F, 0.0F});
        const Color col =
            proj.from_player ? palette::kAcidYellow : palette::kNeonPink;
        renderer.draw_line(cp - vdir * 5.0F, cp, col);
        renderer.draw_rect_filled(RectF{cp.x - 1.0F, cp.y - 1.0F, 2.0F, 2.0F}, palette::kWhite);
    }

    // 5. Bouncing Ticking Grenades + Blast-Radius Telegraph!
    auto gview = reg.view<const PositionComponent, const GrenadeEntityComponent>();
    for (const auto e : gview) {
        const auto& pos = gview.get<const PositionComponent>(e);
        const auto& g = gview.get<const GrenadeEntityComponent>(e);
        const Vec2 ground_cp = wope::components::snap_to_canvas_grid(pos.pos, origin);
        if (!wope::components::is_visible_on_canvas(
                ground_cp - Vec2{g.blast_radius, g.blast_radius},
                Vec2{g.blast_radius * 2.0F, g.blast_radius * 2.0F}, canvas_sz, 16.0F)) {
            continue;
        }

        const wope::f32 fuse_ratio =
            std::clamp(g.fuse_timer / std::max(0.01F, g.max_fuse), 0.0F, 1.0F);
        const wope::f32 blink_hz = 6.0F + (1.0F - fuse_ratio) * 20.0F;
        const bool hot = (static_cast<wope::i32>(ui_clock_sec * blink_hz) & 1) == 0;
        const Color warn_col = hot ? palette::kDangerRed : palette::kAcidYellow;

        // Blast radius warning ring on floor.
        wope::fx::draw_dashed_circle(renderer, ground_cp, g.blast_radius, warn_col,
                                     ui_clock_sec * (2.5F + (1.0F - fuse_ratio) * 6.0F), 24U);
        if (fuse_ratio < 0.35F) {
            wope::fx::draw_pulse_ring(renderer, ground_cp, g.blast_radius, 1.0F - fuse_ratio * 2.8F,
                                      palette::kDangerRed, palette::kAcidYellow);
        }

        // Ground shadow + bouncing elevated grenade sprite.
        renderer.draw_rect_filled(RectF{ground_cp.x - 3.0F, ground_cp.y - 1.0F, 6.0F, 2.0F},
                                  palette::kShadowInk);
        const Vec2 air_cp{ground_cp.x, ground_cp.y - std::round(std::max(0.0F, g.z_height))};
        const FlipMode gflip =
            ((static_cast<wope::i32>(g.spin_angle * 2.0F) & 1) == 0) ? FlipMode::None
                                                                     : FlipMode::Horizontal;
        if (atlas_.props.valid()) {
            renderer.draw_texture(atlas_.props, prop_source_rect(PropSpriteId::GrenadeLive),
                                  RectF{air_cp.x - 8.0F, air_cp.y - 8.0F, 16.0F, 16.0F}, gflip);
        } else {
            renderer.draw_circle_filled(air_cp, 3, palette::kPalmTeal);
        }
        // Ticking fuse spark.
        renderer.draw_rect_filled(RectF{air_cp.x - 1.0F, air_cp.y - 5.0F, 2.0F, 2.0F}, warn_col);
    }

    // 6. Active Boss Rockets.
    auto rview = reg.view<const PositionComponent, const RocketEntityComponent>();
    for (const auto e : rview) {
        const auto& pos = rview.get<const PositionComponent>(e);
        const auto& rkt = rview.get<const RocketEntityComponent>(e);
        const Vec2 cp = wope::components::snap_to_canvas_grid(pos.pos, origin);
        if (!wope::components::is_visible_on_canvas(cp - Vec2{12.0F, 12.0F}, Vec2{24.0F, 24.0F},
                                                    canvas_sz, 16.0F)) {
            continue;
        }
        const Vec2 dir = wope::normalized_or(rkt.direction, Vec2{1.0F, 0.0F});
        const Vec2 tail = cp - dir * 7.0F;
        const Vec2 nose = cp + dir * 5.0F;

        // Fiery exhaust tail.
        const bool flicker = (static_cast<wope::i32>(ui_clock_sec * 28.0F) & 1) == 0;
        const Vec2 flame_end = tail - dir * (flicker ? 6.0F : 4.0F);
        draw_thick_line(renderer, tail, flame_end, palette::kSunsetOrange);
        renderer.draw_line(tail, tail - dir * 3.0F, palette::kAcidYellow);

        // Rocket fuselage + glowing red warhead nose.
        draw_thick_line(renderer, tail, nose, kDarkOutline);
        renderer.draw_line(tail, cp + dir * 2.0F, palette::kWhite);
        renderer.draw_rect_filled(RectF{nose.x - 1.0F, nose.y - 1.0F, 3.0F, 3.0F},
                                  palette::kDangerRed);
        renderer.draw_point(nose, palette::kAcidYellow);
    }

    // 7. Muzzle Flashes.
    for (const auto& mf : sim.muzzle_flashes().items()) {
        const Vec2 cp = wope::components::snap_to_canvas_grid(mf.pos, origin);
        const wope::f32 remain = std::clamp(mf.life / std::max(0.001F, mf.max_life), 0.0F, 1.0F);
        const wope::f32 r = std::max(2.0F, mf.radius * remain);
        wope::fx::draw_radial_burst(renderer, cp, 1.0F, r, 6U, mf.dir.x + mf.dir.y, mf.color);
        renderer.draw_circle_filled(cp, std::max(1, static_cast<wope::i32>(r * 0.45F)),
                                    palette::kWhite);
    }

    // 8. Shockwave Pulse Rings, Multi-Lobe Fireball Explosions, & Rising Bayer Smoke Plumes.
    wope::fx::render_pulse_rings(renderer, sim.pulse_rings(), origin, canvas_sz, 1.0F);
    wope::fx::render_fireballs(renderer, sim.explosions(), origin, canvas_sz, 1.0F);

    constexpr Vec2 kSmokeStripOrigin{
        static_cast<wope::f32>((static_cast<wope::u32>(PropSpriteId::SmokeGreyBase) %
                                kPropSheetCols) *
                               kPropSpriteSize),
        static_cast<wope::f32>((static_cast<wope::u32>(PropSpriteId::SmokeGreyBase) /
                                kPropSheetCols) *
                               kPropSpriteSize),
    };
    sim.smoke_puffs().render(renderer, origin, canvas_sz, atlas_.props, kSmokeStripOrigin,
                             kPropSpriteSize, 4U, 1.0F, 0U);

    // 9. World-Space ECS Particles.
    auto ptview = reg.view<const PositionComponent, const ParticleComponent>();
    for (const auto e : ptview) {
        const auto& pos = ptview.get<const PositionComponent>(e);
        const auto& p = ptview.get<const ParticleComponent>(e);
        const Vec2 cp = wope::components::snap_to_canvas_grid(pos.pos, origin);
        if (!wope::components::is_visible_on_canvas(cp, Vec2{4.0F, 4.0F}, canvas_sz, 4.0F)) {
            continue;
        }
        const wope::f32 sz = static_cast<wope::f32>(std::max<wope::u8>(1U, p.size_px));
        renderer.draw_rect_filled(RectF{cp.x, cp.y, sz, sz}, p.color);
    }

    // 10. Floating Score / Combo / Status Popups.
    auto ftview = reg.view<const PositionComponent, const FloatingTextComponent>();
    for (const auto e : ftview) {
        const auto& pos = ftview.get<const PositionComponent>(e);
        const auto& ft = ftview.get<const FloatingTextComponent>(e);
        const Vec2 cp = wope::components::snap_to_canvas_grid(pos.pos, origin);
        if (!wope::components::is_visible_on_canvas(cp - Vec2{32.0F, 8.0F}, Vec2{64.0F, 16.0F},
                                                    canvas_sz, 16.0F)) {
            continue;
        }
        wope::ui::draw_centered_shadowed_text(renderer, cp.x, cp.y, ft.text, ft.color,
                                              ft.shadow_color, std::max(1, ft.scale));
    }

    // 11. Waypoint Arrow toward Getaway Car when stage is cleared!
    if (sim.stage_enemies_cleared() && sim.game_state() == GameState::Playing &&
        sim.player_entity() != entt::null && reg.valid(sim.player_entity()) &&
        reg.all_of<PositionComponent, HealthComponent>(sim.player_entity())) {
        const auto& php = reg.get<HealthComponent>(sim.player_entity());
        if (php.alive) {
            const auto& ppos = reg.get<PositionComponent>(sim.player_entity());
            const Vec2 to_car = sim.level().exit_car_pos - ppos.pos;
            if (wope::length_sq(to_car) > 40.0F * 40.0F) {
                const Vec2 dir = wope::normalized_or(to_car, Vec2{1.0F, 0.0F});
                const Vec2 p_cp = wope::components::snap_to_canvas_grid(ppos.pos, origin);
                const wope::f32 bounce = std::sin(ui_clock_sec * 10.0F) * 2.5F;
                const bool flash = (static_cast<wope::i32>(ui_clock_sec * 8.0F) & 1) == 0;
                draw_exit_chevron(renderer, p_cp + dir * (20.0F + bounce), dir,
                                  flash ? palette::kNeonCyan : palette::kNeonPink,
                                  palette::kAcidYellow);
            }
        }
    }
}

void FpcRenderer::draw_reticle(wope::Renderer& renderer, const FpcSimulation& sim,
                               const WorldCanvasFrame& frame, wope::f32 ui_clock_sec) const {
    if (sim.game_state() != GameState::Playing) {
        return;
    }
    const auto& reg = sim.registry();
    if (sim.player_entity() == entt::null || !reg.valid(sim.player_entity()) ||
        !reg.all_of<PositionComponent, HealthComponent, PlayerStateComponent>(sim.player_entity())) {
        return;
    }
    const auto& hp = reg.get<HealthComponent>(sim.player_entity());
    if (!hp.alive) {
        return;
    }

    const auto& ppos = reg.get<PositionComponent>(sim.player_entity());
    const auto& ps = reg.get<PlayerStateComponent>(sim.player_entity());
    Vec2 reticle_world = ps.reticle_world_pos;
    if (wope::length_sq(reticle_world) <= 0.01F) {
        const Vec2 aim_dir = reg.all_of<AimDirectionComponent>(sim.player_entity())
                                 ? reg.get<AimDirectionComponent>(sim.player_entity()).dir
                                 : Vec2{1.0F, 0.0F};
        reticle_world = ppos.pos + aim_dir * 42.0F;
    }

    const Vec2 cp = wope::components::snap_to_canvas_grid(reticle_world, frame.world_origin);
    const bool locked = (ps.lock_on_target != entt::null);
    const bool pulse = (static_cast<wope::i32>(ui_clock_sec * 9.0F) & 1) == 0;
    const Color primary = locked ? palette::kNeonPink
                                 : (pulse ? palette::kNeonCyan : palette::kAcidYellow);

    // Subtle dark backing ticks for visibility on bright neon floors.
    const wope::f32 inner = locked ? 3.0F : 2.0F;
    const wope::f32 outer = locked ? 7.0F : 6.0F;
    renderer.draw_line(Vec2{cp.x - outer, cp.y + 1.0F}, Vec2{cp.x - inner, cp.y + 1.0F},
                       kDarkOutline);
    renderer.draw_line(Vec2{cp.x + inner, cp.y + 1.0F}, Vec2{cp.x + outer, cp.y + 1.0F},
                       kDarkOutline);
    renderer.draw_line(Vec2{cp.x + 1.0F, cp.y - outer}, Vec2{cp.x + 1.0F, cp.y - inner},
                       kDarkOutline);
    renderer.draw_line(Vec2{cp.x + 1.0F, cp.y + inner}, Vec2{cp.x + 1.0F, cp.y + outer},
                       kDarkOutline);

    // Crisp neon crosshair arms + white center pixel.
    renderer.draw_line(Vec2{cp.x - outer, cp.y}, Vec2{cp.x - inner, cp.y}, primary);
    renderer.draw_line(Vec2{cp.x + inner, cp.y}, Vec2{cp.x + outer, cp.y}, primary);
    renderer.draw_line(Vec2{cp.x, cp.y - outer}, Vec2{cp.x, cp.y - inner}, primary);
    renderer.draw_line(Vec2{cp.x, cp.y + inner}, Vec2{cp.x, cp.y + outer}, primary);
    renderer.draw_point(cp, palette::kWhite);

    if (locked) {
        draw_neon_corner_brackets(renderer, cp, 6.0F, 2.0F, palette::kAcidYellow);
    }
}

void FpcRenderer::render_hud_pass(wope::Renderer& renderer, const HudSnapshot& hud,
                                  wope::f32 ui_clock_sec, bool muted) const {
    const wope::f32 w = static_cast<wope::f32>(kScreenWidth);
    const wope::f32 h = static_cast<wope::f32>(kHudHeight);
    const bool flash = (static_cast<wope::i32>(ui_clock_sec * 8.0F) & 1) == 0;

    // Hotline Miami 80s neon HUD bar frame.
    renderer.draw_rect_filled(RectF{0.0F, 0.0F, w, h}, palette::kPanelBg);
    renderer.draw_rect_filled(RectF{0.0F, 0.0F, w, 1.0F},
                              (hud.combo_count >= 3U && flash) ? palette::kAcidYellow
                                                               : palette::kNeonPink);
    renderer.draw_rect_filled(RectF{0.0F, h - 1.0F, w, 1.0F}, palette::kNeonCyan);

    // --- LEFT: Weapon Icon + Weapon Name / Ammo + Grenades [G] ---
    const WeaponSpec& spec = weapon_spec(hud.equipped_weapon);
    renderer.draw_rect_filled(RectF{4.0F, 4.0F, 16.0F, 16.0F}, kPanelAlt);
    renderer.draw_rect_outline(RectF{4.0F, 4.0F, 16.0F, 16.0F}, spec.accent_color);
    draw_ui_icon(renderer, atlas_.icons, weapon_to_ui_icon(hud.equipped_weapon), 6.0F, 6.0F, 12.0F);

    char wep_line[32]{};
    Color wep_col = spec.accent_color;
    if (spec.max_ammo > 0) {
        if (hud.ammo <= 0) {
            std::snprintf(wep_line, sizeof(wep_line), "%.*s EMPTY",
                          static_cast<int>(spec.short_label.size()), spec.short_label.data());
            wep_col = flash ? palette::kDangerRed : palette::kAcidYellow;
        } else {
            std::snprintf(wep_line, sizeof(wep_line), "%.*s %d/%d",
                          static_cast<int>(spec.short_label.size()), spec.short_label.data(),
                          static_cast<int>(hud.ammo), static_cast<int>(hud.max_ammo));
        }
    } else {
        std::snprintf(wep_line, sizeof(wep_line), "%.*s", static_cast<int>(spec.name.size()),
                      spec.name.data());
    }
    wope::ui::draw_shadowed_text(renderer, Vec2{24.0F, 5.0F}, wep_line, wep_col,
                                 palette::kShadowInk, 1);

    char frag_line[32]{};
    std::snprintf(frag_line, sizeof(frag_line), "[G] FRAG:%d/%d", static_cast<int>(hud.grenades),
                  static_cast<int>(hud.max_grenades));
    wope::ui::draw_shadowed_text(renderer, Vec2{24.0F, 13.0F}, frag_line,
                                 hud.grenades > 0 ? palette::kAcidYellow : palette::kMutedSlate,
                                 palette::kShadowInk, 1);

    // Subtle vertical divider.
    renderer.draw_rect_filled(RectF{116.0F, 3.0F, 1.0F, h - 6.0F}, kPanelBorderDim);

    // --- CENTER: Stage Label + Remaining Enemies / Clear Status ---
    char stage_line[36]{};
    if (!hud.level_name.empty()) {
        std::snprintf(stage_line, sizeof(stage_line), "S%u:%.*s",
                      static_cast<unsigned>(hud.level_index + 1U),
                      static_cast<int>(std::min<wope::usize>(hud.level_name.size(), 14U)),
                      hud.level_name.data());
    } else {
        std::snprintf(stage_line, sizeof(stage_line), "STAGE %u/%u",
                      static_cast<unsigned>(hud.level_index + 1U),
                      static_cast<unsigned>(kLevelCount));
    }
    wope::ui::draw_centered_shadowed_text(renderer, 164.0F, 5.0F, stage_line, palette::kNeonCyan,
                                          palette::kShadowInk, 1);

    if (hud.stage_cleared) {
        wope::ui::draw_centered_shadowed_text(renderer, 164.0F, 13.0F, "GET TO THE CAR!",
                                              flash ? palette::kAcidYellow : palette::kNeonPink,
                                              palette::kShadowInk, 1);
    } else {
        char foes_line[32]{};
        std::snprintf(foes_line, sizeof(foes_line), "FOES:%u/%u",
                      static_cast<unsigned>(hud.enemies_remaining),
                      static_cast<unsigned>(hud.enemies_total));
        wope::ui::draw_centered_shadowed_text(renderer, 164.0F, 13.0F, foes_line,
                                              hud.enemies_remaining > 0U ? palette::kNeonPink
                                                                         : palette::kPalmTeal,
                                              palette::kShadowInk, 1);
    }

    renderer.draw_rect_filled(RectF{212.0F, 3.0F, 1.0F, h - 6.0F}, kPanelBorderDim);

    // --- RIGHT: Score, Combo Multiplier + Timer Bar, Mute Indicator ---
    char score_line[32]{};
    std::snprintf(score_line, sizeof(score_line), "PTS:%06u%s",
                  static_cast<unsigned>(hud.total_score + hud.stage_score), muted ? " M" : "");
    wope::ui::draw_shadowed_text(renderer, Vec2{218.0F, 5.0F}, score_line, palette::kWhite,
                                 palette::kShadowInk, 1);

    if (hud.combo_count >= 2U && hud.combo_timer > 0.0F) {
        char combo_line[24]{};
        std::snprintf(combo_line, sizeof(combo_line), "x%u COMBO!",
                      static_cast<unsigned>(hud.combo_count));
        const Color combo_col = flash ? palette::kAcidYellow : palette::kNeonPink;
        wope::ui::draw_shadowed_text(renderer, Vec2{218.0F, 12.0F}, combo_line, combo_col,
                                     palette::kShadowInk, 1);
        const wope::f32 ratio =
            std::clamp(hud.combo_timer / std::max(0.05F, hud.combo_window), 0.0F, 1.0F);
        wope::ui::draw_progress_bar(renderer, RectF{218.0F, 19.0F, 96.0F, 3.0F}, ratio, combo_col,
                                    kComboBg, kPanelBorderDim);
    } else if (hud.lock_on_active) {
        wope::ui::draw_shadowed_text(renderer, Vec2{218.0F, 13.0F}, "LOCK-ON ACTIVE",
                                     palette::kNeonPink, palette::kShadowInk, 1);
    } else {
        char hint_line[28]{};
        std::snprintf(hint_line, sizeof(hint_line), "TIME %s%s",
                      format_time_mmss(hud.stage_elapsed_sec).c_str(), muted ? " [MUTE]" : "");
        wope::ui::draw_shadowed_text(renderer, Vec2{218.0F, 13.0F}, hint_line,
                                     palette::kMutedSlate, palette::kShadowInk, 1);
    }
}

void FpcRenderer::render_ui_overlay_pass(wope::Renderer& renderer, const FpcSimulation& sim,
                                         const HudSnapshot& hud, wope::f32 ui_clock_sec,
                                         const FpcRenderConfig& config) const {
    const RectF playfield{0.0F, static_cast<wope::f32>(kHudHeight),
                          static_cast<wope::f32>(kScreenWidth),
                          static_cast<wope::f32>(kPlayfieldHeight)};

    // 1. Cutout-safe damage flash & high-combo neon speedlines during active play.
    if (sim.damage_flash_timer() > 0.0F) {
        wope::fx::draw_screen_impact_flash(renderer, playfield, sim.damage_flash_timer(), 1.0F);
        wope::ui::draw_border_flash(renderer, playfield, 3.0F, palette::kDangerRed);
    }

    if (hud.game_state == GameState::Playing && hud.combo_count >= 3U) {
        const wope::f32 intensity =
            std::clamp(0.22F + static_cast<wope::f32>(hud.combo_count - 3U) * 0.14F, 0.22F, 0.78F);
        wope::fx::draw_screen_speedlines(renderer, playfield, intensity, ui_clock_sec,
                                         palette::kNeonPink);
    }

    // 2. Active gameplay banners & Boss Health Bar.
    if (hud.game_state == GameState::Playing) {
        if (hud.stage_cleared) {
            const bool flash = (static_cast<wope::i32>(ui_clock_sec * 6.0F) & 1) == 0;
            const Color accent = flash ? palette::kNeonCyan : palette::kNeonPink;
            wope::ui::draw_panel(renderer, RectF{44.0F, 28.0F, 232.0F, 15.0F}, palette::kPanelBg,
                                 accent);
            wope::ui::draw_centered_shadowed_text(renderer, 160.0F, 33.0F,
                                                  "STAGE CLEAR - GET TO THE CAR!", accent,
                                                  palette::kShadowInk, 1);
        } else if (sim.banner().active()) {
            wope::ui::draw_banner(renderer, sim.banner(), 160.0F, 30.0F, 296.0F, palette::kPanelBg,
                                  palette::kShadowInk);
        }

        if (hud.boss.active) {
            draw_boss_health_bar(renderer, hud.boss, ui_clock_sec);
        }

        if (config.debug_overlay) {
            wope::ui::draw_fps_badge(renderer, Vec2{4.0F, 28.0F}, config.fps, config.pacing_label,
                                     palette::kPanelBg, palette::kNeonCyan, palette::kNeonCyan);
        }
        return;
    }

    // 3. Full-screen modal overlays by GameState.
    switch (hud.game_state) {
        case GameState::Title:
            draw_title_overlay(renderer, ui_clock_sec);
            break;
        case GameState::PhoneBriefing:
            draw_phone_briefing_overlay(renderer, sim.level().metadata, ui_clock_sec);
            break;
        case GameState::Paused:
            draw_pause_overlay(renderer);
            break;
        case GameState::Dead:
            draw_dead_overlay(renderer, hud, ui_clock_sec);
            break;
        case GameState::StageClear:
            draw_stage_clear_overlay(renderer, sim.level().metadata, hud, ui_clock_sec);
            break;
        case GameState::Victory:
            draw_victory_overlay(renderer, hud, ui_clock_sec);
            break;
        case GameState::Playing:
        default:
            break;
    }
}

void FpcRenderer::draw_boss_health_bar(wope::Renderer& renderer, const BossHudSnapshot& boss,
                                       wope::f32 ui_clock_sec) const {
    const wope::f32 bw = 244.0F;
    const wope::f32 bx = (static_cast<wope::f32>(kScreenWidth) - bw) * 0.5F;
    const wope::f32 by = 222.0F;
    const bool flash = (static_cast<wope::i32>(ui_clock_sec * 14.0F) & 1) == 0;
    const Color border =
        boss.telegraphing ? (flash ? palette::kDangerRed : palette::kAcidYellow) : palette::kNeonPink;

    wope::ui::draw_panel(renderer, RectF{bx - 5.0F, by - 13.0F, bw + 10.0F, 24.0F},
                         palette::kPanelBg, border);

    const char* phase_roman = "I";
    if (boss.phase == BossPhase::Phase2) {
        phase_roman = "II";
    } else if (boss.phase == BossPhase::Phase3) {
        phase_roman = "III";
    }

    char title[72]{};
    if (boss.telegraphing) {
        std::snprintf(title, sizeof(title), "%.*s - PHASE %s [ROCKET LOCK!]",
                      static_cast<int>(boss.name.size()), boss.name.data(), phase_roman);
    } else {
        std::snprintf(title, sizeof(title), "%.*s - PHASE %s", static_cast<int>(boss.name.size()),
                      boss.name.data(), phase_roman);
    }

    wope::ui::draw_centered_shadowed_text(
        renderer, 160.0F, by - 10.0F, title,
        boss.telegraphing && flash ? palette::kDangerRed : palette::kAcidYellow,
        palette::kShadowInk, 1);

    const wope::f32 ratio = std::clamp(boss.hp / std::max(1.0F, boss.max_hp), 0.0F, 1.0F);
    static constexpr std::array<wope::f32, 2> kPhaseMarkers{0.33F, 0.66F};
    const Color fill_col = (boss.phase == BossPhase::Phase3) ? palette::kDangerRed
                                                             : palette::kNeonPink;
    wope::ui::draw_marked_progress_bar(renderer, RectF{bx, by, bw, 8.0F}, ratio, fill_col,
                                       kBossBarBg, palette::kNeonCyan, kPhaseMarkers,
                                       palette::kAcidYellow);
}

void FpcRenderer::draw_title_overlay(wope::Renderer& renderer, wope::f32 ui_clock_sec) const {
    const RectF outer{0.0F, 0.0F, static_cast<wope::f32>(kScreenWidth),
                      static_cast<wope::f32>(kScreenHeight)};
    draw_synthwave_backdrop(renderer, outer, ui_clock_sec);

    // Outer neon frame.
    renderer.draw_rect_outline(RectF{6.0F, 6.0F, 308.0F, 228.0F}, palette::kNeonPink);
    renderer.draw_rect_outline(RectF{8.0F, 8.0F, 304.0F, 224.0F}, palette::kNeonCyan);

    // Animated Hotline-style stacked neon title.
    const wope::f32 bob = std::round(std::sin(ui_clock_sec * 3.0F) * 2.0F);
    draw_slanted_neon_title(renderer, 158.0F, 26.0F + bob, "FLORIDA", palette::kNeonPink,
                            palette::kNeonCyan, 3);
    draw_slanted_neon_title(renderer, 162.0F, 50.0F + bob, "PHONE CALL", palette::kNeonCyan,
                            palette::kNeonPink, 2);

    wope::ui::draw_centered_shadowed_text(renderer, 160.0F, 72.0F,
                                          "MIAMI 1987  -  HIGH-LETHALITY TOP-DOWN ACTION",
                                          palette::kAcidYellow, palette::kShadowInk, 1);

    // Ringing rotary phone emblem center-stage.
    const wope::f32 ring_shake =
        (std::fmod(ui_clock_sec, 1.4F) < 0.45F) ? std::round(std::sin(ui_clock_sec * 50.0F) * 2.0F)
                                                : 0.0F;
    wope::ui::draw_panel(renderer, RectF{92.0F, 92.0F, 136.0F, 40.0F}, palette::kPanelBg,
                         palette::kNeonPink);
    draw_ui_icon(renderer, atlas_.icons, UiIconId::Phone, 102.0F + ring_shake, 100.0F, 24.0F);
    wope::ui::draw_shadowed_text(renderer, Vec2{134.0F, 102.0F}, "RING... RING...",
                                 palette::kNeonCyan, palette::kShadowInk, 1);
    wope::ui::draw_shadowed_text(renderer, Vec2{134.0F, 114.0F}, "4 CALLS WAITING",
                                 palette::kWarmCream, palette::kShadowInk, 1);

    // Flashing call-to-action prompt.
    const bool blink = (static_cast<wope::i32>(ui_clock_sec * 3.5F) & 1) == 0;
    wope::ui::draw_centered_shadowed_text(
        renderer, 160.0F, 148.0F, "PRESS ENTER / SPACE / CLICK TO ANSWER",
        blink ? palette::kAcidYellow : palette::kWhite, palette::kShadowInk, 1);

    // Compact controls cheat-sheet panel.
    wope::ui::draw_panel(renderer, RectF{18.0F, 168.0F, 284.0F, 52.0F}, palette::kPanelBg,
                         kPanelBorderDim);
    wope::ui::draw_centered_shadowed_text(renderer, 160.0F, 175.0F,
                                          "WASD/ARROWS: MOVE    MOUSE: AIM    LMB/SPACE: ATTACK",
                                          palette::kWhite, palette::kShadowInk, 1);
    wope::ui::draw_centered_shadowed_text(renderer, 160.0F, 187.0F,
                                          "RMB/E/F: SWAP OR THROW    G/Q/MMB: FRAG GRENADE",
                                          palette::kNeonCyan, palette::kShadowInk, 1);
    wope::ui::draw_centered_shadowed_text(renderer, 160.0F, 199.0F,
                                          "TAB/C: LOCK-ON   R: INSTANT RESTART   P: PAUSE   M: MUTE",
                                          palette::kMutedSlate, palette::kShadowInk, 1);
    wope::ui::draw_centered_shadowed_text(renderer, 160.0F, 210.0F,
                                          "CLEAR ALL FOES -> ESCAPE TO THE CAR -> DEFEAT EL COMANDANTE",
                                          palette::kNeonPink, palette::kShadowInk, 1);
}

void FpcRenderer::draw_phone_briefing_overlay(wope::Renderer& renderer, const LevelMetadata& meta,
                                              wope::f32 ui_clock_sec) const {
    const bool ring_burst = std::fmod(ui_clock_sec, 1.2F) < 0.45F;
    const wope::f32 shake = ring_burst ? std::round(std::sin(ui_clock_sec * 55.0F) * 2.0F) : 0.0F;
    const bool blink = (static_cast<wope::i32>(ui_clock_sec * 4.0F) & 1) == 0;

    // Rotary-phone incoming call modal card.
    const RectF box{18.0F, 34.0F, 284.0F, 180.0F};
    wope::ui::draw_panel(renderer, box, palette::kPanelBg, meta.accent_primary);
    renderer.draw_rect_outline(RectF{box.x + 2.0F, box.y + 2.0F, box.w - 4.0F, box.h - 4.0F},
                               meta.accent_secondary);

    // Header band with ringing rotary phone icon.
    renderer.draw_rect_filled(RectF{box.x + 4.0F, box.y + 4.0F, box.w - 8.0F, 34.0F}, kPanelAlt);
    draw_ui_icon(renderer, atlas_.icons, UiIconId::Phone, box.x + 12.0F + shake, box.y + 9.0F,
                 24.0F);

    wope::ui::draw_shadowed_text(renderer, Vec2{box.x + 44.0F, box.y + 10.0F},
                                 ring_burst ? "RING RING... INCOMING CALL" : "LINE CONNECTED - MIAMI",
                                 ring_burst ? palette::kAcidYellow : palette::kNeonCyan,
                                 palette::kShadowInk, 1);

    char stage_hdr[64]{};
    std::snprintf(stage_hdr, sizeof(stage_hdr), "STAGE %u/%u: %.*s",
                  static_cast<unsigned>(meta.level_index + 1U),
                  static_cast<unsigned>(kLevelCount), static_cast<int>(meta.code_name.size()),
                  meta.code_name.data());
    wope::ui::draw_shadowed_text(renderer, Vec2{box.x + 44.0F, box.y + 22.0F}, stage_hdr,
                                 palette::kNeonPink, palette::kShadowInk, 1);

    // Address & caller metadata.
    char addr_line[72]{};
    std::snprintf(addr_line, sizeof(addr_line), "LOC: %.*s", static_cast<int>(meta.address.size()),
                  meta.address.data());
    wope::ui::draw_shadowed_text(renderer, Vec2{box.x + 14.0F, box.y + 46.0F}, addr_line,
                                 palette::kNeonCyan, palette::kShadowInk, 1);

    char caller_line[72]{};
    std::snprintf(caller_line, sizeof(caller_line), "VOICE: \"%.*s\"",
                  static_cast<int>(meta.caller_name.size()), meta.caller_name.data());
    wope::ui::draw_shadowed_text(renderer, Vec2{box.x + 14.0F, box.y + 58.0F}, caller_line,
                                 palette::kMutedSlate, palette::kShadowInk, 1);

    // Mission briefing transcript panel.
    wope::ui::draw_panel(renderer, RectF{box.x + 12.0F, box.y + 72.0F, box.w - 24.0F, 60.0F},
                         palette::kMidnightBg, kPanelBorderDim);
    wope::ui::draw_shadowed_text(renderer, Vec2{box.x + 20.0F, box.y + 82.0F}, meta.briefing_line1,
                                 palette::kWarmCream, palette::kShadowInk, 1);
    wope::ui::draw_shadowed_text(renderer, Vec2{box.x + 20.0F, box.y + 96.0F}, meta.briefing_line2,
                                 palette::kWarmCream, palette::kShadowInk, 1);
    wope::ui::draw_shadowed_text(renderer, Vec2{box.x + 20.0F, box.y + 110.0F}, meta.briefing_line3,
                                 palette::kAcidYellow, palette::kShadowInk, 1);

    if (meta.is_boss_level) {
        wope::ui::draw_centered_shadowed_text(renderer, 160.0F, box.y + 140.0F,
                                              "! WARNING: ROCKET-LAUNCHER BOSS AHEAD !",
                                              blink ? palette::kDangerRed : palette::kSunsetOrange,
                                              palette::kShadowInk, 1);
    } else {
        char target_line[64]{};
        std::snprintf(target_line, sizeof(target_line), "RANK A: %u PTS   RANK S: %u PTS",
                      static_cast<unsigned>(meta.target_score_a),
                      static_cast<unsigned>(meta.target_score_s));
        wope::ui::draw_centered_shadowed_text(renderer, 160.0F, box.y + 140.0F, target_line,
                                              palette::kPalmTeal, palette::kShadowInk, 1);
    }

    wope::ui::draw_centered_shadowed_text(
        renderer, 160.0F, box.y + 158.0F, "PRESS ENTER / SPACE / CLICK TO HANG UP & GO",
        blink ? palette::kAcidYellow : palette::kWhite, palette::kShadowInk, 1);
}

void FpcRenderer::draw_pause_overlay(wope::Renderer& renderer) const {
    const RectF box{38.0F, 52.0F, 244.0F, 136.0F};
    wope::ui::draw_panel(renderer, box, palette::kPanelBg, palette::kNeonCyan);
    renderer.draw_rect_outline(RectF{box.x + 2.0F, box.y + 2.0F, box.w - 4.0F, box.h - 4.0F},
                               palette::kNeonPink);

    draw_slanted_neon_title(renderer, 160.0F, box.y + 12.0F, "PAUSED", palette::kNeonCyan,
                            palette::kNeonPink, 2);

    wope::ui::draw_centered_shadowed_text(renderer, 160.0F, box.y + 42.0F,
                                          "WASD/ARROWS: MOVE   MOUSE: AIM", palette::kWhite,
                                          palette::kShadowInk, 1);
    wope::ui::draw_centered_shadowed_text(renderer, 160.0F, box.y + 54.0F,
                                          "LMB/SPACE: ATTACK   RMB/E: SWAP/THROW",
                                          palette::kWarmCream, palette::kShadowInk, 1);
    wope::ui::draw_centered_shadowed_text(renderer, 160.0F, box.y + 66.0F,
                                          "G/Q/MMB: GRENADE   TAB/C: LOCK-ON",
                                          palette::kAcidYellow, palette::kShadowInk, 1);
    wope::ui::draw_centered_shadowed_text(renderer, 160.0F, box.y + 78.0F,
                                          "WALK INTO DOORS OR PRESS E TO KICK OPEN",
                                          palette::kMutedSlate, palette::kShadowInk, 1);

    renderer.draw_rect_filled(RectF{box.x + 14.0F, box.y + 94.0F, box.w - 28.0F, 1.0F},
                              kPanelBorderDim);

    wope::ui::draw_centered_shadowed_text(renderer, 160.0F, box.y + 104.0F,
                                          "P / ESC: RESUME     R: RESTART STAGE",
                                          palette::kNeonCyan, palette::kShadowInk, 1);
    wope::ui::draw_centered_shadowed_text(renderer, 160.0F, box.y + 118.0F,
                                          "M: MUTE AUDIO       Q: RETURN TO TITLE",
                                          palette::kNeonPink, palette::kShadowInk, 1);
}

void FpcRenderer::draw_dead_overlay(wope::Renderer& renderer, const HudSnapshot& hud,
                                    wope::f32 ui_clock_sec) const {
    const RectF playfield{0.0F, static_cast<wope::f32>(kHudHeight),
                          static_cast<wope::f32>(kScreenWidth),
                          static_cast<wope::f32>(kPlayfieldHeight)};
    const bool pulse = (static_cast<wope::i32>(ui_clock_sec * 8.0F) & 1) == 0;
    wope::ui::draw_border_flash(renderer, playfield, 4.0F,
                                pulse ? palette::kDangerRed : palette::kNeonPink);

    const RectF box{38.0F, 70.0F, 244.0F, 106.0F};
    wope::ui::draw_panel(renderer, box, palette::kPanelBg, palette::kDangerRed);
    renderer.draw_rect_outline(RectF{box.x + 2.0F, box.y + 2.0F, box.w - 4.0F, box.h - 4.0F},
                               palette::kBloodDark);

    draw_ui_icon(renderer, atlas_.icons, UiIconId::Skull, box.x + 16.0F, box.y + 14.0F, 24.0F);
    draw_ui_icon(renderer, atlas_.icons, UiIconId::Skull, box.x + box.w - 40.0F, box.y + 14.0F,
                 24.0F);

    draw_slanted_neon_title(renderer, 160.0F, box.y + 18.0F, "YOU ARE DEAD", palette::kDangerRed,
                            palette::kNeonPink, 2);

    wope::ui::draw_centered_shadowed_text(
        renderer, 160.0F, box.y + 46.0F, "PRESS R TO INSTANT-RESTART",
        pulse ? palette::kAcidYellow : palette::kWhite, palette::kShadowInk, 1);

    char stats[72]{};
    std::snprintf(stats, sizeof(stats), "STAGE PTS: %u   MAX COMBO: x%u   DEATHS: %u",
                  static_cast<unsigned>(hud.stage_score), static_cast<unsigned>(hud.max_combo),
                  static_cast<unsigned>(hud.deaths));
    wope::ui::draw_centered_shadowed_text(renderer, 160.0F, box.y + 66.0F, stats,
                                          palette::kWarmCream, palette::kShadowInk, 1);

    wope::ui::draw_centered_shadowed_text(renderer, 160.0F, box.y + 84.0F,
                                          "SPACE / CLICK: RETRY     ESC / Q: TITLE",
                                          palette::kMutedSlate, palette::kShadowInk, 1);
}

void FpcRenderer::draw_stage_clear_overlay(wope::Renderer& renderer, const LevelMetadata& meta,
                                           const HudSnapshot& hud, wope::f32 ui_clock_sec) const {
    const bool blink = (static_cast<wope::i32>(ui_clock_sec * 4.0F) & 1) == 0;
    const RectF box{26.0F, 36.0F, 268.0F, 174.0F};
    wope::ui::draw_panel(renderer, box, palette::kPanelBg, palette::kNeonCyan);
    renderer.draw_rect_outline(RectF{box.x + 2.0F, box.y + 2.0F, box.w - 4.0F, box.h - 4.0F},
                               palette::kNeonPink);

    draw_slanted_neon_title(renderer, 160.0F, box.y + 12.0F, "STAGE CLEAR!", palette::kNeonCyan,
                            palette::kNeonPink, 2);

    char sub[64]{};
    std::snprintf(sub, sizeof(sub), "STAGE %u: %.*s", static_cast<unsigned>(meta.level_index + 1U),
                  static_cast<int>(meta.code_name.size()), meta.code_name.data());
    wope::ui::draw_centered_shadowed_text(renderer, 160.0F, box.y + 34.0F, sub,
                                          palette::kAcidYellow, palette::kShadowInk, 1);

    // Left column stats.
    char line1[48]{};
    std::snprintf(line1, sizeof(line1), "STAGE SCORE:  %u", static_cast<unsigned>(hud.stage_score));
    wope::ui::draw_shadowed_text(renderer, Vec2{box.x + 18.0F, box.y + 56.0F}, line1,
                                 palette::kWhite, palette::kShadowInk, 1);

    char line2[48]{};
    std::snprintf(line2, sizeof(line2), "TOTAL SCORE:  %u", static_cast<unsigned>(hud.total_score));
    wope::ui::draw_shadowed_text(renderer, Vec2{box.x + 18.0F, box.y + 70.0F}, line2,
                                 palette::kNeonCyan, palette::kShadowInk, 1);

    char line3[48]{};
    std::snprintf(line3, sizeof(line3), "CLEAR TIME:   %s",
                  format_time_mmss(hud.stage_elapsed_sec).c_str());
    wope::ui::draw_shadowed_text(renderer, Vec2{box.x + 18.0F, box.y + 84.0F}, line3,
                                 palette::kWarmCream, palette::kShadowInk, 1);

    char line4[48]{};
    std::snprintf(line4, sizeof(line4), "MAX COMBO:    x%u", static_cast<unsigned>(hud.max_combo));
    wope::ui::draw_shadowed_text(renderer, Vec2{box.x + 18.0F, box.y + 98.0F}, line4,
                                 palette::kNeonPink, palette::kShadowInk, 1);

    char line5[48]{};
    std::snprintf(line5, sizeof(line5), "DEATHS:       %u", static_cast<unsigned>(hud.deaths));
    wope::ui::draw_shadowed_text(renderer, Vec2{box.x + 18.0F, box.y + 112.0F}, line5,
                                 palette::kMutedSlate, palette::kShadowInk, 1);

    // Right column giant Rank Emblem.
    const RectF rank_box{box.x + box.w - 78.0F, box.y + 54.0F, 60.0F, 66.0F};
    const Color rank_col = (hud.rank == StageRank::S)
                               ? palette::kAcidYellow
                               : ((hud.rank == StageRank::A) ? palette::kNeonPink
                                                             : palette::kNeonCyan);
    wope::ui::draw_panel(renderer, rank_box, kPanelAlt, rank_col);
    wope::ui::draw_centered_shadowed_text(renderer, rank_box.x + rank_box.w * 0.5F,
                                          rank_box.y + 8.0F, "RANK", palette::kWhite,
                                          palette::kShadowInk, 1);
    draw_slanted_neon_title(renderer, rank_box.x + rank_box.w * 0.5F, rank_box.y + 26.0F,
                            rank_label(hud.rank), rank_col, palette::kNeonPink, 4);

    wope::ui::draw_centered_shadowed_text(
        renderer, 160.0F, box.y + 140.0F, "PRESS ENTER / SPACE / CLICK FOR NEXT CALL",
        blink ? palette::kAcidYellow : palette::kWhite, palette::kShadowInk, 1);
    wope::ui::draw_centered_shadowed_text(renderer, 160.0F, box.y + 154.0F, "R: REPLAY STAGE",
                                          palette::kMutedSlate, palette::kShadowInk, 1);
}

void FpcRenderer::draw_victory_overlay(wope::Renderer& renderer, const HudSnapshot& hud,
                                       wope::f32 ui_clock_sec) const {
    const RectF outer{0.0F, 0.0F, static_cast<wope::f32>(kScreenWidth),
                      static_cast<wope::f32>(kScreenHeight)};
    draw_synthwave_backdrop(renderer, outer, ui_clock_sec);

    const bool blink = (static_cast<wope::i32>(ui_clock_sec * 4.0F) & 1) == 0;
    const RectF box{22.0F, 26.0F, 276.0F, 188.0F};
    wope::ui::draw_panel(renderer, box, palette::kPanelBg, palette::kAcidYellow);
    renderer.draw_rect_outline(RectF{box.x + 2.0F, box.y + 2.0F, box.w - 4.0F, box.h - 4.0F},
                               palette::kNeonPink);

    draw_slanted_neon_title(renderer, 160.0F, box.y + 12.0F, "VICTORY!", palette::kAcidYellow,
                            palette::kNeonPink, 3);
    wope::ui::draw_centered_shadowed_text(renderer, 160.0F, box.y + 38.0F,
                                          "ALL CALLS ANSWERED - EL COMANDANTE IS DOWN!",
                                          palette::kNeonCyan, palette::kShadowInk, 1);

    // Final score + overall rank.
    const wope::u32 final_score = hud.total_score;
    StageRank overall_rank = StageRank::C;
    if (final_score >= 28000U) {
        overall_rank = StageRank::S;
    } else if (final_score >= 18000U) {
        overall_rank = StageRank::A;
    } else if (final_score >= 10000U) {
        overall_rank = StageRank::B;
    }

    const RectF score_card{box.x + 18.0F, box.y + 56.0F, 168.0F, 76.0F};
    wope::ui::draw_panel(renderer, score_card, kPanelAlt, palette::kNeonCyan);

    char total_line[48]{};
    std::snprintf(total_line, sizeof(total_line), "FINAL SCORE: %u",
                  static_cast<unsigned>(final_score));
    wope::ui::draw_shadowed_text(renderer, Vec2{score_card.x + 10.0F, score_card.y + 14.0F},
                                 total_line, palette::kAcidYellow, palette::kShadowInk, 1);

    char combo_line[48]{};
    std::snprintf(combo_line, sizeof(combo_line), "BEST COMBO:  x%u",
                  static_cast<unsigned>(hud.max_combo));
    wope::ui::draw_shadowed_text(renderer, Vec2{score_card.x + 10.0F, score_card.y + 30.0F},
                                 combo_line, palette::kNeonPink, palette::kShadowInk, 1);

    char death_line[48]{};
    std::snprintf(death_line, sizeof(death_line), "STAGE DEATHS: %u",
                  static_cast<unsigned>(hud.deaths));
    wope::ui::draw_shadowed_text(renderer, Vec2{score_card.x + 10.0F, score_card.y + 46.0F},
                                 death_line, palette::kWarmCream, palette::kShadowInk, 1);

    wope::ui::draw_shadowed_text(renderer, Vec2{score_card.x + 10.0F, score_card.y + 60.0F},
                                 "MIAMI BELONGS TO THE NIGHT.", palette::kMutedSlate,
                                 palette::kShadowInk, 1);

    // Final Rank Badge.
    const RectF rank_card{box.x + box.w - 80.0F, box.y + 56.0F, 62.0F, 76.0F};
    wope::ui::draw_panel(renderer, rank_card, kPanelAlt, palette::kAcidYellow);
    wope::ui::draw_centered_shadowed_text(renderer, rank_card.x + rank_card.w * 0.5F,
                                          rank_card.y + 10.0F, "RANK", palette::kWhite,
                                          palette::kShadowInk, 1);
    draw_slanted_neon_title(renderer, rank_card.x + rank_card.w * 0.5F, rank_card.y + 30.0F,
                            rank_label(overall_rank), palette::kAcidYellow, palette::kNeonPink, 4);

    wope::ui::draw_centered_shadowed_text(
        renderer, 160.0F, box.y + 148.0F, "ENTER / SPACE / R: PLAY AGAIN",
        blink ? palette::kAcidYellow : palette::kWhite, palette::kShadowInk, 1);
    wope::ui::draw_centered_shadowed_text(renderer, 160.0F, box.y + 164.0F,
                                          "ESC / Q: RETURN TO TITLE", palette::kNeonCyan,
                                          palette::kShadowInk, 1);
}

}  // namespace florida_phone_call
