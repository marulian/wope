#include "fpc_audio.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <span>

namespace florida_phone_call {

namespace {

using wope::SynthWaveform;
using wope::ToneParams;

// 80s dark-synthwave bass & arpeggio pitch tables (Hz).
// Standard action groove: A minor / F / G / E7 driving outrun bass (16-step pattern).
constexpr std::array<wope::f32, 16U> kActionBassHz = {
    55.00F,  55.00F, 110.00F, 55.00F,  // A1 A1 A2 A1
    55.00F,  55.00F, 110.00F, 65.41F,  // A1 A1 A2 C2
    43.65F,  43.65F,  87.31F, 43.65F,  // F1 F1 F2 F1
    49.00F,  49.00F,  98.00F, 41.20F,  // G1 G1 G2 E1
};

// Neon synthwave upper arpeggio overlay (played on combo heat & accent steps).
constexpr std::array<wope::f32, 16U> kActionArpHz = {
    440.00F, 523.25F, 659.25F, 523.25F,  // A4 C5 E5 C5
    440.00F, 659.25F, 783.99F, 659.25F,  // A4 E5 G5 E5
    349.23F, 440.00F, 523.25F, 659.25F,  // F4 A4 C5 E5
    392.00F, 493.88F, 587.33F, 659.25F,  // G4 B4 D5 E5
};

// Boss fight industrial darksynth riff: D Phrygian relentless pulse (16-step pattern).
constexpr std::array<wope::f32, 16U> kBossBassHz = {
    73.42F, 73.42F, 146.83F, 73.42F,  // D2 D2 D3 D2
    77.78F, 73.42F, 155.56F, 73.42F,  // Eb2 D2 Eb3 D2
    87.31F, 73.42F, 174.61F, 87.31F,  // F2 D2 F3 F2
    77.78F, 77.78F, 110.00F, 65.41F,  // Eb2 Eb2 A2 C2
};

constexpr std::array<wope::f32, 16U> kBossLeadHz = {
    293.66F, 0.0F,   311.13F, 293.66F,  // D4 - Eb4 D4
    349.23F, 0.0F,   311.13F, 0.0F,     // F4 - Eb4 -
    440.00F, 0.0F,   466.16F, 440.00F,  // A4 - Bb4 A4
    349.23F, 311.13F, 293.66F, 0.0F,    // F4 Eb4 D4 -
};

// Moody Miami sunset title screen synthwave progression (8-step slow arpeggio).
constexpr std::array<wope::f32, 8U> kTitleBassHz = {
    110.00F, 110.00F, 87.31F, 87.31F, 130.81F, 130.81F, 98.00F, 82.41F,
};

constexpr std::array<wope::f32, 8U> kTitleArpHz = {
    440.00F, 523.25F, 659.25F, 523.25F, 587.33F, 659.25F, 783.99F, 659.25F,
};

}  // namespace

FpcAudio::FpcAudio(wope::AudioDevice& device) noexcept : device_(device) {}

void FpcAudio::attach_events(wope::EventBus& events) {
    detach_events(events);
    auto& d = events.dispatcher();
    d.sink<ShotFiredEvent>().connect<&FpcAudio::on_shot_fired>(this);
    d.sink<ExplosionEvent>().connect<&FpcAudio::on_explosion>(this);
    d.sink<EnemyKilledEvent>().connect<&FpcAudio::on_enemy_killed>(this);
    d.sink<PlayerDamagedEvent>().connect<&FpcAudio::on_player_damaged>(this);
    d.sink<DoorKickedEvent>().connect<&FpcAudio::on_door_kicked>(this);
    d.sink<GlassShatteredEvent>().connect<&FpcAudio::on_glass_shattered>(this);
    d.sink<BossPhaseEvent>().connect<&FpcAudio::on_boss_phase>(this);
    d.sink<LevelClearedEvent>().connect<&FpcAudio::on_level_cleared>(this);
    d.sink<WeaponActionEvent>().connect<&FpcAudio::on_weapon_action>(this);
}

void FpcAudio::detach_events(wope::EventBus& events) {
    auto& d = events.dispatcher();
    d.sink<ShotFiredEvent>().disconnect(this);
    d.sink<ExplosionEvent>().disconnect(this);
    d.sink<EnemyKilledEvent>().disconnect(this);
    d.sink<PlayerDamagedEvent>().disconnect(this);
    d.sink<DoorKickedEvent>().disconnect(this);
    d.sink<GlassShatteredEvent>().disconnect(this);
    d.sink<BossPhaseEvent>().disconnect(this);
    d.sink<LevelClearedEvent>().disconnect(this);
    d.sink<WeaponActionEvent>().disconnect(this);
}

void FpcAudio::reset_music_clock() noexcept {
    music_step_timer_ = 0.0F;
    music_step_index_ = 0U;
    phone_ring_timer_ = 0.0F;
}

std::vector<wope::ToneParams> FpcAudio::build_sfx_sequence(FpcSfxId id) {
    switch (id) {
        case FpcSfxId::PistolShot:
            // Crisp 9mm crack + snappy chamber punch
            return {
                ToneParams{2650.0F, 580.0F, 0.068F, 0.28F, SynthWaveform::Noise, 0.000F},
                ToneParams{330.0F, 92.0F, 0.055F, 0.22F, SynthWaveform::Triangle, 0.000F},
                ToneParams{940.0F, 260.0F, 0.032F, 0.14F, SynthWaveform::Square, 0.004F},
            };

        case FpcSfxId::ShotgunBlast:
            // Thunderous 12G boom + sub kick + iconic delayed pump-rack click-clack
            return {
                ToneParams{1950.0F, 175.0F, 0.175F, 0.35F, SynthWaveform::Noise, 0.000F},
                ToneParams{170.0F, 40.0F, 0.185F, 0.32F, SynthWaveform::Triangle, 0.000F},
                ToneParams{1380.0F, 960.0F, 0.035F, 0.13F, SynthWaveform::Square, 0.165F},
                ToneParams{1720.0F, 1260.0F, 0.040F, 0.14F, SynthWaveform::Square, 0.220F},
            };

        case FpcSfxId::BatSwing:
            // Wide athletic bat air whoosh
            return {
                ToneParams{480.0F, 1460.0F, 0.088F, 0.17F, SynthWaveform::Noise, 0.000F},
                ToneParams{210.0F, 105.0F, 0.085F, 0.14F, SynthWaveform::Triangle, 0.008F},
            };

        case FpcSfxId::BatHit:
            // Visceral wooden crack + bone-crunching low thwack
            return {
                ToneParams{460.0F, 145.0F, 0.058F, 0.28F, SynthWaveform::Square, 0.000F},
                ToneParams{2450.0F, 480.0F, 0.068F, 0.27F, SynthWaveform::Noise, 0.000F},
                ToneParams{150.0F, 48.0F, 0.100F, 0.30F, SynthWaveform::Triangle, 0.005F},
            };

        case FpcSfxId::UnarmedPunch:
            // Tight meaty street-brawl jab
            return {
                ToneParams{225.0F, 68.0F, 0.072F, 0.24F, SynthWaveform::Triangle, 0.000F},
                ToneParams{1240.0F, 340.0F, 0.048F, 0.19F, SynthWaveform::Noise, 0.000F},
            };

        case FpcSfxId::WeaponThrow:
            // Spinning thrown-weapon whistle
            return {
                ToneParams{480.0F, 780.0F, 0.050F, 0.15F, SynthWaveform::Triangle, 0.000F},
                ToneParams{720.0F, 310.0F, 0.065F, 0.14F, SynthWaveform::Triangle, 0.048F},
                ToneParams{1400.0F, 720.0F, 0.075F, 0.10F, SynthWaveform::Noise, 0.010F},
            };

        case FpcSfxId::WeaponPickup:
            // Tactile metallic slide-lock pickup chime
            return {
                ToneParams{540.0F, 640.0F, 0.042F, 0.16F, SynthWaveform::Square, 0.000F},
                ToneParams{880.0F, 1080.0F, 0.052F, 0.18F, SynthWaveform::Square, 0.042F},
            };

        case FpcSfxId::DryFire:
            // Sharp empty-chamber metallic click
            return {
                ToneParams{1980.0F, 1240.0F, 0.024F, 0.18F, SynthWaveform::Square, 0.000F},
                ToneParams{1420.0F, 920.0F, 0.022F, 0.12F, SynthWaveform::Noise, 0.026F},
            };

        case FpcSfxId::GrenadeThrow:
            // Metallic pin pull + lobbed whoosh
            return {
                ToneParams{1720.0F, 2280.0F, 0.036F, 0.18F, SynthWaveform::Square, 0.000F},
                ToneParams{420.0F, 860.0F, 0.085F, 0.16F, SynthWaveform::Noise, 0.038F},
                ToneParams{320.0F, 180.0F, 0.065F, 0.13F, SynthWaveform::Triangle, 0.045F},
            };

        case FpcSfxId::GrenadeBounce:
            // Hollow metallic frag casing clink on tile/concrete
            return {
                ToneParams{1260.0F, 880.0F, 0.042F, 0.19F, SynthWaveform::Triangle, 0.000F},
                ToneParams{1680.0F, 1180.0F, 0.030F, 0.11F, SynthWaveform::Square, 0.004F},
            };

        case FpcSfxId::GrenadeExplode:
            // Heavy frag blast + shrapnel snap + seismic bass shockwave
            return {
                ToneParams{3500.0F, 380.0F, 0.125F, 0.32F, SynthWaveform::Noise, 0.000F},
                ToneParams{540.0F, 78.0F, 0.360F, 0.36F, SynthWaveform::Noise, 0.015F},
                ToneParams{138.0F, 32.0F, 0.340F, 0.35F, SynthWaveform::Triangle, 0.000F},
            };

        case FpcSfxId::RocketLaunch:
            // RPG-87 booster ignition pop + rushing thruster roar
            return {
                ToneParams{390.0F, 130.0F, 0.065F, 0.28F, SynthWaveform::Square, 0.000F},
                ToneParams{460.0F, 1880.0F, 0.160F, 0.26F, SynthWaveform::Noise, 0.012F},
                ToneParams{1580.0F, 480.0F, 0.230F, 0.22F, SynthWaveform::Noise, 0.140F},
                ToneParams{160.0F, 72.0F, 0.200F, 0.24F, SynthWaveform::Triangle, 0.000F},
            };

        case FpcSfxId::RocketExplode:
            // Massive boss rocket detonation + deep shock rumble + flying debris
            return {
                ToneParams{2950.0F, 240.0F, 0.155F, 0.36F, SynthWaveform::Noise, 0.000F},
                ToneParams{390.0F, 52.0F, 0.460F, 0.38F, SynthWaveform::Noise, 0.020F},
                ToneParams{114.0F, 26.0F, 0.440F, 0.36F, SynthWaveform::Triangle, 0.000F},
                ToneParams{1840.0F, 620.0F, 0.120F, 0.16F, SynthWaveform::Square, 0.095F},
            };

        case FpcSfxId::BossTelegraph:
            // Urgent rising laser-lock warning chirps before boss fires rocket
            return {
                ToneParams{520.0F, 520.0F, 0.065F, 0.20F, SynthWaveform::Square, 0.000F},
                ToneParams{780.0F, 780.0F, 0.065F, 0.22F, SynthWaveform::Square, 0.090F},
                ToneParams{1040.0F, 1340.0F, 0.105F, 0.24F, SynthWaveform::Square, 0.180F},
            };

        case FpcSfxId::BossPhaseShift:
            // Enraged cartel boss synth siren + subterranean roar
            return {
                ToneParams{148.0F, 58.0F, 0.380F, 0.34F, SynthWaveform::Triangle, 0.000F},
                ToneParams{660.0F, 200.0F, 0.360F, 0.28F, SynthWaveform::Noise, 0.000F},
                ToneParams{220.0F, 660.0F, 0.240F, 0.24F, SynthWaveform::Square, 0.075F},
                ToneParams{660.0F, 440.0F, 0.190F, 0.22F, SynthWaveform::Square, 0.315F},
            };

        case FpcSfxId::GlassShatter:
            // Sparkling cascade of breaking Miami plate-glass windows
            return {
                ToneParams{7400.0F, 2400.0F, 0.140F, 0.25F, SynthWaveform::Noise, 0.000F},
                ToneParams{2850.0F, 2150.0F, 0.055F, 0.16F, SynthWaveform::Square, 0.014F},
                ToneParams{3680.0F, 2860.0F, 0.050F, 0.14F, SynthWaveform::Square, 0.046F},
                ToneParams{2380.0F, 1740.0F, 0.060F, 0.12F, SynthWaveform::Square, 0.084F},
            };

        case FpcSfxId::DoorKick:
            // Heavy boot-kick slamming wood door off latch
            return {
                ToneParams{182.0F, 50.0F, 0.115F, 0.31F, SynthWaveform::Triangle, 0.000F},
                ToneParams{1140.0F, 230.0F, 0.125F, 0.27F, SynthWaveform::Noise, 0.000F},
                ToneParams{1480.0F, 690.0F, 0.042F, 0.16F, SynthWaveform::Square, 0.018F},
            };

        case FpcSfxId::EnemyHit:
            // Crisp impact thud
            return {
                ToneParams{230.0F, 86.0F, 0.062F, 0.22F, SynthWaveform::Triangle, 0.000F},
                ToneParams{1420.0F, 410.0F, 0.052F, 0.19F, SynthWaveform::Noise, 0.000F},
            };

        case FpcSfxId::EnemyDie:
            // Punchy Hotline-style lethal takedown crunch + low collapse
            return {
                ToneParams{1880.0F, 330.0F, 0.088F, 0.25F, SynthWaveform::Noise, 0.000F},
                ToneParams{325.0F, 68.0F, 0.155F, 0.26F, SynthWaveform::Triangle, 0.010F},
            };

        case FpcSfxId::PlayerDie:
            // Brutal VHS tape-stop synth crash
            return {
                ToneParams{2150.0F, 220.0F, 0.170F, 0.30F, SynthWaveform::Noise, 0.000F},
                ToneParams{311.13F, 146.83F, 0.160F, 0.25F, SynthWaveform::Square, 0.000F},
                ToneParams{233.08F, 98.00F, 0.175F, 0.24F, SynthWaveform::Square, 0.140F},
                ToneParams{155.56F, 55.00F, 0.260F, 0.26F, SynthWaveform::Triangle, 0.280F},
            };

        case FpcSfxId::ComboUp:
            // Electric neon arcade combo ding (scaled upward with combo count!)
            return {
                ToneParams{659.25F, 659.25F, 0.055F, 0.17F, SynthWaveform::Square, 0.000F},
                ToneParams{987.77F, 1046.50F, 0.085F, 0.19F, SynthWaveform::Square, 0.052F},
                ToneParams{1318.51F, 1318.51F, 0.075F, 0.12F, SynthWaveform::Triangle, 0.052F},
            };

        case FpcSfxId::PhoneRing:
            // Classic 80s rotary telephone double-trill ring
            return {
                ToneParams{1180.0F, 1420.0F, 0.065F, 0.19F, SynthWaveform::Square, 0.000F},
                ToneParams{1420.0F, 1180.0F, 0.065F, 0.19F, SynthWaveform::Square, 0.070F},
                ToneParams{1180.0F, 1420.0F, 0.065F, 0.19F, SynthWaveform::Square, 0.140F},
                ToneParams{1420.0F, 1180.0F, 0.065F, 0.17F, SynthWaveform::Square, 0.210F},
            };

        case FpcSfxId::PhonePickup:
            // Crisp receiver lift click + brief Miami dial-tone hum
            return {
                ToneParams{740.0F, 440.0F, 0.036F, 0.19F, SynthWaveform::Square, 0.000F},
                ToneParams{1600.0F, 820.0F, 0.025F, 0.14F, SynthWaveform::Noise, 0.000F},
                ToneParams{350.0F, 350.0F, 0.110F, 0.15F, SynthWaveform::Triangle, 0.045F},
            };

        case FpcSfxId::StageClear:
            // Triumphant 80s neon Miami synthwave clear arpeggio (A4 -> C5 -> E5 -> A5)
            return {
                ToneParams{440.00F, 440.00F, 0.095F, 0.21F, SynthWaveform::Square, 0.000F},
                ToneParams{523.25F, 523.25F, 0.095F, 0.21F, SynthWaveform::Square, 0.090F},
                ToneParams{659.25F, 659.25F, 0.105F, 0.22F, SynthWaveform::Square, 0.180F},
                ToneParams{880.00F, 880.00F, 0.260F, 0.24F, SynthWaveform::Square, 0.280F},
                ToneParams{220.00F, 220.00F, 0.300F, 0.20F, SynthWaveform::Triangle, 0.280F},
            };

        case FpcSfxId::VictoryFanfare:
            // Full 80s sunset heroic synthwave finale fanfare
            return {
                ToneParams{293.66F, 293.66F, 0.100F, 0.22F, SynthWaveform::Square, 0.000F},
                ToneParams{349.23F, 349.23F, 0.100F, 0.22F, SynthWaveform::Square, 0.100F},
                ToneParams{440.00F, 440.00F, 0.110F, 0.23F, SynthWaveform::Square, 0.200F},
                ToneParams{523.25F, 523.25F, 0.115F, 0.24F, SynthWaveform::Square, 0.310F},
                ToneParams{587.33F, 587.33F, 0.340F, 0.26F, SynthWaveform::Square, 0.425F},
                ToneParams{880.00F, 880.00F, 0.340F, 0.19F, SynthWaveform::Triangle, 0.425F},
            };

        case FpcSfxId::MenuBlip:
        case FpcSfxId::Count:
        default:
            // Snappy neon UI confirmation blip
            return {
                ToneParams{880.0F, 1174.66F, 0.045F, 0.16F, SynthWaveform::Square, 0.000F},
            };
    }
}

void FpcAudio::play_sfx(FpcSfxId id, wope::f32 pitch_scale) {
    const auto seq = build_sfx_sequence(id);
    if (!seq.empty()) {
        device_.play_sequence(std::span<const ToneParams>{seq.data(), seq.size()}, pitch_scale);
    }
}

void FpcAudio::update_music(wope::f32 dt, GameState state, bool boss_active, wope::u32 combo_count) {
    if (!music_enabled_ || !std::isfinite(dt) || dt <= 0.0F) {
        return;
    }
    const wope::f32 clamped_dt = std::min(dt, 0.1F);

    if (state == GameState::PhoneBriefing) {
        // Periodic 80s rotary phone ringing during the mission call briefing.
        phone_ring_timer_ -= clamped_dt;
        if (phone_ring_timer_ <= 0.0F) {
            play_sfx(FpcSfxId::PhoneRing, 1.0F);
            phone_ring_timer_ = 1.90F;
        }
        return;
    }

    // Reset ring timer outside briefing so the next call rings promptly on entry.
    phone_ring_timer_ = 0.15F;

    if (state == GameState::Title) {
        // Atmospheric slow Miami neon sunset pulse (~104 BPM eighth notes).
        constexpr wope::f32 kTitleStepSec = 0.285F;
        music_step_timer_ += clamped_dt;
        if (music_step_timer_ < kTitleStepSec) {
            return;
        }
        music_step_timer_ -= kTitleStepSec;
        const wope::usize step = static_cast<wope::usize>(music_step_index_ % kTitleBassHz.size());
        ++music_step_index_;

        device_.play_tone(ToneParams{
            .freq_start_hz = kTitleBassHz[step],
            .freq_end_hz = kTitleBassHz[step],
            .duration_sec = 0.20F,
            .volume = 0.065F,
            .waveform = SynthWaveform::Triangle,
            .delay_sec = 0.0F,
        });
        if ((step & 1U) == 0U) {
            device_.play_tone(ToneParams{
                .freq_start_hz = kTitleArpHz[step],
                .freq_end_hz = kTitleArpHz[step],
                .duration_sec = 0.13F,
                .volume = 0.042F,
                .waveform = SynthWaveform::Square,
                .delay_sec = 0.0F,
            });
        }
        return;
    }

    if (state != GameState::Playing) {
        return;
    }

    // Driving Hotline Miami 80s dark-synthwave 16th-note pulse during live combat!
    const wope::f32 step_sec =
        boss_active ? 0.104F : (combo_count >= 3U ? 0.109F : 0.118F);
    music_step_timer_ += clamped_dt;
    if (music_step_timer_ < step_sec) {
        return;
    }
    music_step_timer_ -= step_sec;

    const wope::usize step = static_cast<wope::usize>(music_step_index_ % 16U);
    ++music_step_index_;

    const wope::f32 bass_hz = boss_active ? kBossBassHz[step] : kActionBassHz[step];
    const bool is_downbeat = (step % 4U) == 0U;
    const bool is_offbeat_hat = (step % 4U) == 2U;

    // 1) Rolling darksynth bass pulse (warm triangle sub + punchy octave accent).
    device_.play_tone(ToneParams{
        .freq_start_hz = bass_hz,
        .freq_end_hz = bass_hz * 0.985F,
        .duration_sec = step_sec * 0.82F,
        .volume = is_downbeat ? 0.095F : 0.072F,
        .waveform = SynthWaveform::Triangle,
        .delay_sec = 0.0F,
    });

    // 2) Crisp 80s LinnDrum-style hi-hat / kick accent ticks (kept light so SFX cut through).
    if (is_downbeat) {
        device_.play_tone(ToneParams{
            .freq_start_hz = boss_active ? 115.0F : 98.0F,
            .freq_end_hz = 38.0F,
            .duration_sec = 0.055F,
            .volume = 0.085F,
            .waveform = SynthWaveform::Triangle,
            .delay_sec = 0.0F,
        });
    } else if (is_offbeat_hat) {
        device_.play_tone(ToneParams{
            .freq_start_hz = 6200.0F,
            .freq_end_hz = 4200.0F,
            .duration_sec = 0.022F,
            .volume = 0.038F,
            .waveform = SynthWaveform::Noise,
            .delay_sec = 0.0F,
        });
    }

    // 3) Boss lead riff OR combo-fueled neon synthwave arpeggio shimmer!
    if (boss_active) {
        const wope::f32 lead_hz = kBossLeadHz[step];
        if (lead_hz > 0.0F) {
            device_.play_tone(ToneParams{
                .freq_start_hz = lead_hz,
                .freq_end_hz = lead_hz,
                .duration_sec = step_sec * 0.78F,
                .volume = 0.058F,
                .waveform = SynthWaveform::Square,
                .delay_sec = 0.0F,
            });
        }
    } else if (combo_count >= 2U || (step % 2U) == 0U) {
        const wope::f32 arp_hz = kActionArpHz[step];
        const wope::f32 arp_vol = combo_count >= 3U ? 0.052F : 0.034F;
        device_.play_tone(ToneParams{
            .freq_start_hz = arp_hz,
            .freq_end_hz = arp_hz,
            .duration_sec = step_sec * 0.65F,
            .volume = arp_vol,
            .waveform = SynthWaveform::Square,
            .delay_sec = 0.0F,
        });
    }
}

void FpcAudio::on_shot_fired(const ShotFiredEvent& evt) {
    const wope::f32 pitch = evt.is_player ? 1.0F : 0.89F;
    switch (evt.weapon) {
        case WeaponType::Pistol:
            play_sfx(FpcSfxId::PistolShot, pitch);
            break;
        case WeaponType::Shotgun:
            play_sfx(FpcSfxId::ShotgunBlast, pitch);
            break;
        case WeaponType::BossRocketLauncher:
            play_sfx(FpcSfxId::RocketLaunch, 1.0F);
            break;
        case WeaponType::Bat:
            play_sfx(FpcSfxId::BatSwing, pitch);
            break;
        case WeaponType::Grenade:
            play_sfx(FpcSfxId::GrenadeThrow, pitch);
            break;
        case WeaponType::Unarmed:
        default:
            play_sfx(FpcSfxId::UnarmedPunch, pitch);
            break;
    }
}

void FpcAudio::on_explosion(const ExplosionEvent& evt) {
    play_sfx(evt.from_boss ? FpcSfxId::RocketExplode : FpcSfxId::GrenadeExplode, 1.0F);
}

void FpcAudio::on_enemy_killed(const EnemyKilledEvent& evt) {
    if (evt.killed_by == WeaponType::Bat) {
        play_sfx(FpcSfxId::BatHit, evt.is_boss ? 0.78F : 1.0F);
    } else {
        play_sfx(FpcSfxId::EnemyDie, evt.is_boss ? 0.72F : 1.0F);
    }

    if (evt.combo_count >= 2U) {
        const wope::f32 combo_pitch =
            std::min(1.85F, 1.0F + 0.085F * static_cast<wope::f32>(evt.combo_count - 1U));
        play_sfx(FpcSfxId::ComboUp, combo_pitch);
    }
}

void FpcAudio::on_player_damaged(const PlayerDamagedEvent& evt) {
    if (evt.lethal || evt.remaining_hp <= 0.0F) {
        play_sfx(FpcSfxId::PlayerDie, 1.0F);
    } else {
        play_sfx(FpcSfxId::EnemyHit, 0.82F);
    }
}

void FpcAudio::on_door_kicked(const DoorKickedEvent& evt) {
    play_sfx(FpcSfxId::DoorKick, evt.stunned_count > 0U ? 1.08F : 1.0F);
}

void FpcAudio::on_glass_shattered(const GlassShatteredEvent& /*evt*/) {
    play_sfx(FpcSfxId::GlassShatter, 1.0F);
}

void FpcAudio::on_boss_phase(const BossPhaseEvent& evt) {
    const wope::f32 pitch = evt.new_phase == BossPhase::Phase3 ? 1.15F : 1.0F;
    play_sfx(FpcSfxId::BossPhaseShift, pitch);
}

void FpcAudio::on_level_cleared(const LevelClearedEvent& evt) {
    play_sfx(evt.is_final_level ? FpcSfxId::VictoryFanfare : FpcSfxId::StageClear, 1.0F);
}

void FpcAudio::on_weapon_action(const WeaponActionEvent& evt) {
    const wope::f32 pitch = evt.is_player ? 1.0F : 0.90F;
    switch (evt.action) {
        case WeaponActionKind::Pickup:
            play_sfx(FpcSfxId::WeaponPickup, pitch);
            break;
        case WeaponActionKind::Drop:
            play_sfx(FpcSfxId::MenuBlip, 0.65F);
            break;
        case WeaponActionKind::Throw:
            play_sfx(FpcSfxId::WeaponThrow, pitch);
            break;
        case WeaponActionKind::DryFire:
            play_sfx(FpcSfxId::DryFire, pitch);
            break;
        case WeaponActionKind::MeleeSwing:
            play_sfx(evt.weapon == WeaponType::Bat ? FpcSfxId::BatSwing : FpcSfxId::UnarmedPunch,
                     pitch);
            break;
        case WeaponActionKind::GrenadeThrow:
            play_sfx(FpcSfxId::GrenadeThrow, pitch);
            break;
        case WeaponActionKind::GrenadeBounce:
            play_sfx(FpcSfxId::GrenadeBounce, pitch);
            break;
        case WeaponActionKind::BossTelegraph:
            play_sfx(FpcSfxId::BossTelegraph, 1.0F);
            break;
    }
}

}  // namespace florida_phone_call
