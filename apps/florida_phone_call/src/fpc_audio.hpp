#pragma once

/**
 * @file fpc_audio.hpp
 * @brief Procedural 80s retro synth SFX and dark-synthwave bass pulse driver built over
 *        wope::AudioDevice and wope::EventBus.
 */

#include <vector>

#include "fpc_types.hpp"
#include "wope/audio/audio_device.hpp"
#include "wope/core/events.hpp"
#include "wope/core/types.hpp"

namespace florida_phone_call {

enum class FpcSfxId : wope::u8 {
    PistolShot = 0,
    ShotgunBlast = 1,
    BatSwing = 2,
    BatHit = 3,
    UnarmedPunch = 4,
    WeaponThrow = 5,
    WeaponPickup = 6,
    DryFire = 7,
    GrenadeThrow = 8,
    GrenadeBounce = 9,
    GrenadeExplode = 10,
    RocketLaunch = 11,
    RocketExplode = 12,
    BossTelegraph = 13,
    BossPhaseShift = 14,
    GlassShatter = 15,
    DoorKick = 16,
    EnemyHit = 17,
    EnemyDie = 18,
    PlayerDie = 19,
    ComboUp = 20,
    PhoneRing = 21,
    PhonePickup = 22,
    StageClear = 23,
    VictoryFanfare = 24,
    MenuBlip = 25,
    Count = 26,
};

/// Procedural synth SFX + synthwave bass pulse controller for Florida Phone Call.
/// Subscribes to EventBus gameplay events and synthesizes all sounds via wope::AudioDevice.
class FpcAudio : public wope::NonCopyable {
public:
    explicit FpcAudio(wope::AudioDevice& device) noexcept;
    ~FpcAudio() = default;

    void attach_events(wope::EventBus& events);
    void detach_events(wope::EventBus& events);

    void play_sfx(FpcSfxId id, wope::f32 pitch_scale = 1.0F);
    void update_music(wope::f32 dt, GameState state, bool boss_active, wope::u32 combo_count);

    void set_music_enabled(bool enabled) noexcept { music_enabled_ = enabled; }
    [[nodiscard]] bool music_enabled() const noexcept { return music_enabled_; }
    void reset_music_clock() noexcept;

    /// Pure deterministic tone-sequence builder (useful for headless audio verification).
    [[nodiscard]] static std::vector<wope::ToneParams> build_sfx_sequence(FpcSfxId id);

private:
    void on_shot_fired(const ShotFiredEvent& evt);
    void on_explosion(const ExplosionEvent& evt);
    void on_enemy_killed(const EnemyKilledEvent& evt);
    void on_player_damaged(const PlayerDamagedEvent& evt);
    void on_door_kicked(const DoorKickedEvent& evt);
    void on_glass_shattered(const GlassShatteredEvent& evt);
    void on_boss_phase(const BossPhaseEvent& evt);
    void on_level_cleared(const LevelClearedEvent& evt);
    void on_weapon_action(const WeaponActionEvent& evt);

    wope::AudioDevice& device_;
    bool music_enabled_{true};
    wope::f32 music_step_timer_{0.0F};
    wope::u32 music_step_index_{0U};
    wope::f32 phone_ring_timer_{0.0F};
};

}  // namespace florida_phone_call
