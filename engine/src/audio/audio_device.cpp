#include "wope/audio/audio_device.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <array>
#include <cmath>

#include "wope/core/log.hpp"

namespace wope {

namespace {

constexpr u32 kSampleRate = 22050U;
constexpr usize kMaxVoices = 8U;
constexpr usize kMixChunkSamples = 256U;

struct SynthVoice {
    bool active{false};
    ToneParams params{};
    u32 delay_samples{0U};
    u32 elapsed_samples{0U};
    u32 total_samples{0U};
    f32 phase{0.0F};
    u32 lfsr{0xACE1U};
    f32 held_noise{0.0F};

    [[nodiscard]] u32 remaining_samples() const noexcept {
        if (!active) {
            return 0U;
        }
        const u32 play_rem = total_samples > elapsed_samples ? (total_samples - elapsed_samples) : 0U;
        return delay_samples + play_rem;
    }
};

[[nodiscard]] f32 step_lfsr(u32& lfsr) noexcept {
    const u32 bit = ((lfsr >> 0U) ^ (lfsr >> 2U) ^ (lfsr >> 3U) ^ (lfsr >> 5U)) & 1U;
    lfsr = (lfsr >> 1U) | (bit << 15U);
    if (lfsr == 0U) {
        lfsr = 0xACE1U;
    }
    return (lfsr & 1U) != 0U ? 1.0F : -1.0F;
}

[[nodiscard]] f32 sample_voice(SynthVoice& voice, u32 sample_rate) noexcept {
    if (!voice.active) {
        return 0.0F;
    }
    if (voice.delay_samples > 0U) {
        --voice.delay_samples;
        return 0.0F;
    }
    if (voice.total_samples == 0U || voice.elapsed_samples >= voice.total_samples) {
        voice.active = false;
        return 0.0F;
    }

    const f32 progress = static_cast<f32>(voice.elapsed_samples) /
                         static_cast<f32>(voice.total_samples);
    const f32 freq = std::max(
        20.0F, voice.params.freq_start_hz +
                   (voice.params.freq_end_hz - voice.params.freq_start_hz) * progress);

    const f32 prev_phase = voice.phase;
    voice.phase += freq / static_cast<f32>(sample_rate);
    if (voice.phase >= 1.0F) {
        voice.phase -= std::floor(voice.phase);
    }

    f32 wave = 0.0F;
    switch (voice.params.waveform) {
        case SynthWaveform::Square:
            wave = voice.phase < 0.5F ? 1.0F : -1.0F;
            break;
        case SynthWaveform::Triangle:
            wave = voice.phase < 0.5F ? (4.0F * voice.phase - 1.0F)
                                      : (3.0F - 4.0F * voice.phase);
            break;
        case SynthWaveform::Noise:
            if (voice.phase < prev_phase || voice.elapsed_samples == 0U) {
                voice.held_noise = step_lfsr(voice.lfsr);
            }
            wave = voice.held_noise;
            break;
    }

    // Fast linear attack (5ms) and decay envelope to prevent clicks.
    const f32 attack_samples = std::max(1.0F, static_cast<f32>(sample_rate) * 0.005F);
    const f32 attack_env = std::min(1.0F, static_cast<f32>(voice.elapsed_samples) / attack_samples);
    const f32 release_env = 1.0F - progress * 0.85F;
    const f32 amp = std::clamp(voice.params.volume, 0.0F, 1.0F) * attack_env * release_env;

    ++voice.elapsed_samples;
    if (voice.elapsed_samples >= voice.total_samples) {
        voice.active = false;
    }
    return wave * amp;
}

}  // namespace

struct AudioDevice::Impl {
    SDL_AudioStream* stream{nullptr};
    bool audio_subsystem_init{false};
    bool muted{false};
    std::array<SynthVoice, kMaxVoices> voices{};

    static void SDLCALL stream_callback(void* userdata, SDL_AudioStream* stream,
                                        int additional_amount, int /*total_amount*/) {
        auto* self = static_cast<Impl*>(userdata);
        if (self == nullptr || stream == nullptr || additional_amount <= 0) {
            return;
        }

        usize remaining = static_cast<usize>(additional_amount) / sizeof(f32);
        std::array<f32, kMixChunkSamples> chunk{};

        while (remaining > 0U) {
            const usize count = std::min(remaining, kMixChunkSamples);
            for (usize i = 0U; i < count; ++i) {
                f32 mix = 0.0F;
                if (!self->muted) {
                    for (auto& voice : self->voices) {
                        if (voice.active) {
                            mix += sample_voice(voice, kSampleRate);
                        }
                    }
                }
                chunk[i] = std::clamp(mix, -0.95F, 0.95F);
            }

            SDL_PutAudioStreamData(stream, chunk.data(), static_cast<int>(count * sizeof(f32)));
            remaining -= count;
        }
    }
};

AudioDevice::AudioDevice() : impl_(std::make_unique<Impl>()) {}

AudioDevice::~AudioDevice() {
    shutdown();
}

bool AudioDevice::initialize() {
    if (impl_ == nullptr) {
        impl_ = std::make_unique<Impl>();
    }
    if (impl_->stream != nullptr) {
        return true;
    }

    if (!SDL_InitSubSystem(SDL_INIT_AUDIO)) {
        Log::write(LogLevel::Info, "AudioDevice",
                   "SDL audio subsystem unavailable; running silently");
        return false;
    }
    impl_->audio_subsystem_init = true;

    SDL_AudioSpec spec{};
    spec.format = SDL_AUDIO_F32;
    spec.channels = 1;
    spec.freq = static_cast<int>(kSampleRate);

    impl_->stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec,
                                              &Impl::stream_callback, impl_.get());
    if (impl_->stream == nullptr) {
        Log::write(LogLevel::Info, "AudioDevice",
                   "Audio playback device unavailable; running silently");
        SDL_QuitSubSystem(SDL_INIT_AUDIO);
        impl_->audio_subsystem_init = false;
        return false;
    }

    if (!SDL_ResumeAudioStreamDevice(impl_->stream)) {
        Log::write(LogLevel::Info, "AudioDevice", SDL_GetError());
    }
    return true;
}

void AudioDevice::shutdown() {
    if (impl_ == nullptr) {
        return;
    }

    if (impl_->stream != nullptr) {
        SDL_DestroyAudioStream(impl_->stream);
        impl_->stream = nullptr;
    }
    if (impl_->audio_subsystem_init) {
        SDL_QuitSubSystem(SDL_INIT_AUDIO);
        impl_->audio_subsystem_init = false;
    }
    for (auto& voice : impl_->voices) {
        voice.active = false;
    }
}

bool AudioDevice::is_ready() const noexcept {
    return impl_ != nullptr && impl_->stream != nullptr;
}

void AudioDevice::set_muted(bool muted) noexcept {
    if (impl_ == nullptr) {
        return;
    }
    if (impl_->stream != nullptr) {
        SDL_LockAudioStream(impl_->stream);
        impl_->muted = muted;
        SDL_UnlockAudioStream(impl_->stream);
    } else {
        impl_->muted = muted;
    }
}

bool AudioDevice::is_muted() const noexcept {
    return impl_ != nullptr && impl_->muted;
}

void AudioDevice::play_tone(const ToneParams& params) {
    if (impl_ == nullptr || impl_->stream == nullptr || params.duration_sec <= 0.0F) {
        return;
    }

    SDL_LockAudioStream(impl_->stream);
    if (!impl_->muted) {
        SynthVoice* slot = &impl_->voices[0];
        u32 min_remaining = slot->remaining_samples();
        for (auto& voice : impl_->voices) {
            if (!voice.active) {
                slot = &voice;
                break;
            }
            const u32 rem = voice.remaining_samples();
            if (rem < min_remaining) {
                min_remaining = rem;
                slot = &voice;
            }
        }
        *slot = SynthVoice{
            .active = true,
            .params = params,
            .delay_samples =
                static_cast<u32>(std::max(0.0F, params.delay_sec) * static_cast<f32>(kSampleRate)),
            .elapsed_samples = 0U,
            .total_samples = static_cast<u32>(
                std::max(1.0F, params.duration_sec * static_cast<f32>(kSampleRate))),
            .phase = 0.0F,
            .lfsr = 0xACE1U,
            .held_noise = 0.0F,
        };
    }
    SDL_UnlockAudioStream(impl_->stream);
}

void AudioDevice::synthesize_tone_samples(const ToneParams& params, u32 sample_rate,
                                          f32* out_samples, usize sample_count) noexcept {
    if (out_samples == nullptr || sample_count == 0U) {
        return;
    }
    if (sample_rate == 0U || params.duration_sec <= 0.0F) {
        for (usize i = 0U; i < sample_count; ++i) {
            out_samples[i] = 0.0F;
        }
        return;
    }

    SynthVoice voice{
        .active = true,
        .params = params,
        .delay_samples =
            static_cast<u32>(std::max(0.0F, params.delay_sec) * static_cast<f32>(sample_rate)),
        .elapsed_samples = 0U,
        .total_samples = static_cast<u32>(
            std::max(1.0F, params.duration_sec * static_cast<f32>(sample_rate))),
        .phase = 0.0F,
        .lfsr = 0xACE1U,
        .held_noise = 0.0F,
    };

    for (usize i = 0U; i < sample_count; ++i) {
        out_samples[i] = std::clamp(sample_voice(voice, sample_rate), -1.0F, 1.0F);
    }
}

}  // namespace wope
