#pragma once

/**
 * @file audio_device.hpp
 * @brief Procedural chiptune audio synthesis subsystem wrapping SDL3 audio streams privately.
 */

#include <memory>
#include <span>

#include "wope/core/types.hpp"

namespace wope {

enum class SynthWaveform : u8 {
    Square = 0,
    Triangle = 1,
    Noise = 2
};

struct ToneParams {
    f32 freq_start_hz{440.0F};
    f32 freq_end_hz{440.0F};
    f32 duration_sec{0.10F};
    f32 volume{0.25F};
    SynthWaveform waveform{SynthWaveform::Square};
    f32 delay_sec{0.0F};
};

struct AmbientNoiseParams {
    f32 volume{0.0F};
    f32 lowpass_hz{2200.0F};
    f32 highpass_hz{360.0F};
    f32 modulation_hz{0.16F};
    f32 modulation_depth{0.15F};
    f32 droplet_rate{0.0F};

    [[nodiscard]] static constexpr AmbientNoiseParams silent() noexcept {
        return AmbientNoiseParams{.volume = 0.0F};
    }

    [[nodiscard]] static constexpr AmbientNoiseParams rain(f32 volume = 0.095F) noexcept {
        return AmbientNoiseParams{
            .volume = volume,
            .lowpass_hz = 2250.0F,
            .highpass_hz = 380.0F,
            .modulation_hz = 0.16F,
            .modulation_depth = 0.15F,
            .droplet_rate = 0.45F,
        };
    }

    [[nodiscard]] static constexpr AmbientNoiseParams overcast_wind(f32 volume = 0.040F) noexcept {
        return AmbientNoiseParams{
            .volume = volume,
            .lowpass_hz = 560.0F,
            .highpass_hz = 160.0F,
            .modulation_hz = 0.12F,
            .modulation_depth = 0.28F,
            .droplet_rate = 0.0F,
        };
    }
};

class AudioDevice : NonCopyable {
public:
    AudioDevice();
    ~AudioDevice();

    bool initialize();
    void shutdown();

    [[nodiscard]] bool is_ready() const noexcept;
    void set_muted(bool muted) noexcept;
    [[nodiscard]] bool is_muted() const noexcept;

    void play_tone(const ToneParams& params);
    void play_sequence(std::span<const ToneParams> notes, f32 pitch_scale = 1.0F);
    void set_ambient_noise(const AmbientNoiseParams& params) noexcept;

    static void synthesize_tone_samples(const ToneParams& params, u32 sample_rate,
                                        f32* out_samples, usize sample_count) noexcept;
    static void synthesize_ambient_samples(const AmbientNoiseParams& params, u32 sample_rate,
                                           f32* out_samples, usize sample_count) noexcept;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_{};
};

}  // namespace wope
