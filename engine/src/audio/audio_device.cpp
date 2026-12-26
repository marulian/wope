#include "wope/audio/audio_device.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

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

constexpr f32 kTwoPi = 6.28318530717958647692F;

struct AmbientNoiseState {
    AmbientNoiseParams params{};
    f32 target_gain{0.0F};
    f32 current_gain{0.0F};
    f32 gain_alpha{0.00025F};
    f32 alpha_lp{0.5F};
    f32 alpha_hp{0.1F};
    f32 alpha_drop_lp{0.55F};
    f32 drop_decay{0.99F};
    f32 drop_prob{0.0F};
    f32 mod_depth{0.0F};
    f32 lfo_inc_a{0.0F};
    f32 lfo_inc_b{0.0F};
    f32 lfo_phase_a{0.0F};
    f32 lfo_phase_b{0.27F};
    f32 pink_b0{0.0F};
    f32 pink_b1{0.0F};
    f32 pink_b2{0.0F};
    f32 hp_low{0.0F};
    f32 lp1{0.0F};
    f32 lp2{0.0F};
    f32 drop_lp{0.0F};
    f32 drop_env{0.0F};
    u32 rng_state{0x5A17C9B3U};
};

[[nodiscard]] u32 next_xorshift32(u32& state) noexcept {
    u32 x = state == 0U ? 0x5A17C9B3U : state;
    x ^= x << 13U;
    x ^= x >> 17U;
    x ^= x << 5U;
    state = x;
    return x;
}

[[nodiscard]] f32 uniform_unit(u32 bits) noexcept {
    return static_cast<f32>(bits >> 8U) * (1.0F / 16777215.0F);
}

void configure_ambient_state(AmbientNoiseState& state, const AmbientNoiseParams& params,
                             u32 sample_rate) noexcept {
    state.params = params;
    state.target_gain = std::clamp(params.volume, 0.0F, 0.35F);
    if (sample_rate == 0U) {
        return;
    }

    const f32 sr = static_cast<f32>(sample_rate);
    // ~180ms smooth exponential fade in/out for click-free transitions.
    state.gain_alpha = 1.0F - std::exp(-1.0F / (0.18F * sr));
    if (state.target_gain <= 0.0F) {
        return;
    }

    const f32 nyquist_safe = sr * 0.45F;
    const f32 lp_hz = std::clamp(params.lowpass_hz, 80.0F, nyquist_safe);
    const f32 hp_hz = std::clamp(params.highpass_hz, 20.0F, std::min(lp_hz * 0.85F, nyquist_safe));
    const f32 drop_lp_hz = std::clamp(lp_hz * 1.35F, 400.0F, nyquist_safe);

    state.alpha_lp = 1.0F - std::exp(-kTwoPi * lp_hz / sr);
    state.alpha_hp = 1.0F - std::exp(-kTwoPi * hp_hz / sr);
    state.alpha_drop_lp = 1.0F - std::exp(-kTwoPi * drop_lp_hz / sr);
    // Soft ~6ms droplet splash decay.
    state.drop_decay = std::exp(-1.0F / (0.006F * sr));

    const f32 droplet_rate = std::clamp(params.droplet_rate, 0.0F, 1.0F);
    state.drop_prob = (droplet_rate * 42.0F) / sr;

    const f32 mod_hz = std::clamp(params.modulation_hz, 0.0F, 2.0F);
    state.mod_depth = std::clamp(params.modulation_depth, 0.0F, 0.5F);
    state.lfo_inc_a = mod_hz / sr;
    state.lfo_inc_b = (mod_hz * 1.6180339F) / sr;
}

[[nodiscard]] f32 sample_ambient(AmbientNoiseState& state) noexcept {
    state.current_gain += state.gain_alpha * (state.target_gain - state.current_gain);
    if (state.target_gain <= 0.0F && state.current_gain < 0.00001F) {
        state.current_gain = 0.0F;
        return 0.0F;
    }

    // Full-rate uniform white noise in [-1, 1] (no 1-bit LFSR metallic buzz).
    const f32 white = uniform_unit(next_xorshift32(state.rng_state)) * 2.0F - 1.0F;

    // Paul Kellet 3-pole economy pinking filter for warm -3 dB/oct rain spectrum.
    state.pink_b0 = 0.99765F * state.pink_b0 + white * 0.0990460F;
    state.pink_b1 = 0.96300F * state.pink_b1 + white * 0.2965164F;
    state.pink_b2 = 0.57000F * state.pink_b2 + white * 1.0526913F;
    const f32 pink = (state.pink_b0 + state.pink_b1 + state.pink_b2 + white * 0.1848F) * 0.20F;

    // 1-pole high-pass removes sub-bass mud; cascaded 2-pole low-pass tames harsh hiss.
    state.hp_low += state.alpha_hp * (pink - state.hp_low);
    const f32 hp_out = pink - state.hp_low;
    state.lp1 += state.alpha_lp * (hp_out - state.lp1);
    state.lp2 += state.alpha_lp * (state.lp1 - state.lp2);

    // Optional soft organic raindrop micro-patter (band-limited noise burst, no tonal clicks).
    f32 bed = state.lp2;
    if (state.drop_prob > 0.0F || state.drop_env > 0.0005F) {
        const f32 u = uniform_unit(next_xorshift32(state.rng_state));
        if (state.drop_prob > 0.0F && u < state.drop_prob) {
            const f32 strength = 0.18F + 0.34F * uniform_unit(next_xorshift32(state.rng_state));
            state.drop_env = std::min(0.85F, state.drop_env + strength);
        }
        state.drop_lp += state.alpha_drop_lp * (white - state.drop_lp);
        bed += state.drop_lp * state.drop_env * 0.14F;
        state.drop_env *= state.drop_decay;
        if (state.drop_env < 0.0001F) {
            state.drop_env = 0.0F;
        }
    }

    // Two incommensurate slow sines create natural non-periodic rainfall swells.
    f32 swell = 1.0F;
    if (state.mod_depth > 0.0F && state.lfo_inc_a > 0.0F) {
        state.lfo_phase_a += state.lfo_inc_a;
        if (state.lfo_phase_a >= 1.0F) {
            state.lfo_phase_a -= 1.0F;
        }
        state.lfo_phase_b += state.lfo_inc_b;
        if (state.lfo_phase_b >= 1.0F) {
            state.lfo_phase_b -= 1.0F;
        }
        const f32 lfo = 0.68F * std::sin(kTwoPi * state.lfo_phase_a) +
                        0.32F * std::sin(kTwoPi * state.lfo_phase_b);
        swell = 1.0F + state.mod_depth * lfo;
    }

    return bed * swell * state.current_gain;
}

}  // namespace

struct AudioDevice::Impl {
    SDL_AudioStream* stream{nullptr};
    bool audio_subsystem_init{false};
    bool muted{false};
    std::array<SynthVoice, kMaxVoices> voices{};
    AmbientNoiseState ambient{};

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
                    mix += sample_ambient(self->ambient);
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
    impl_->ambient = AmbientNoiseState{};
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

namespace {

[[nodiscard]] bool make_synth_voice(const ToneParams& raw, f32 pitch_scale, u32 sample_rate,
                                    SynthVoice& out_voice) noexcept {
    if (sample_rate == 0U || !std::isfinite(raw.duration_sec) || raw.duration_sec <= 0.0F) {
        return false;
    }
    const f32 safe_pitch =
        std::isfinite(pitch_scale) ? std::clamp(pitch_scale, 0.125F, 8.0F) : 1.0F;
    ToneParams clean = raw;
    clean.freq_start_hz =
        std::isfinite(raw.freq_start_hz) ? std::clamp(raw.freq_start_hz * safe_pitch, 20.0F, 16000.0F)
                                         : 440.0F;
    clean.freq_end_hz =
        std::isfinite(raw.freq_end_hz) ? std::clamp(raw.freq_end_hz * safe_pitch, 20.0F, 16000.0F)
                                       : clean.freq_start_hz;
    clean.duration_sec = std::clamp(raw.duration_sec, 0.001F, 30.0F);
    clean.volume = std::isfinite(raw.volume) ? std::clamp(raw.volume, 0.0F, 1.0F) : 0.0F;
    clean.delay_sec =
        std::isfinite(raw.delay_sec) ? std::clamp(raw.delay_sec, 0.0F, 30.0F) : 0.0F;

    const f64 max_u32_d = static_cast<f64>(std::numeric_limits<u32>::max());
    const f64 sr_d = static_cast<f64>(sample_rate);
    const u32 delay_samples = static_cast<u32>(
        std::clamp(static_cast<f64>(clean.delay_sec) * sr_d, 0.0, max_u32_d));
    const u32 total_samples = static_cast<u32>(
        std::clamp(static_cast<f64>(clean.duration_sec) * sr_d, 1.0, max_u32_d));

    out_voice = SynthVoice{
        .active = true,
        .params = clean,
        .delay_samples = delay_samples,
        .elapsed_samples = 0U,
        .total_samples = total_samples,
        .phase = 0.0F,
        .lfsr = 0xACE1U,
        .held_noise = 0.0F,
    };
    return true;
}

void enqueue_voice_locked(std::array<SynthVoice, kMaxVoices>& voices, const ToneParams& raw,
                          f32 pitch_scale) noexcept {
    SynthVoice candidate{};
    if (!make_synth_voice(raw, pitch_scale, kSampleRate, candidate)) {
        return;
    }
    SynthVoice* slot = &voices[0];
    u32 min_remaining = slot->remaining_samples();
    for (auto& voice : voices) {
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
    *slot = candidate;
}

}  // namespace

void AudioDevice::play_tone(const ToneParams& params) {
    if (impl_ == nullptr || impl_->stream == nullptr || !std::isfinite(params.duration_sec) ||
        params.duration_sec <= 0.0F) {
        return;
    }

    SDL_LockAudioStream(impl_->stream);
    if (!impl_->muted) {
        enqueue_voice_locked(impl_->voices, params, 1.0F);
    }
    SDL_UnlockAudioStream(impl_->stream);
}

void AudioDevice::play_sequence(std::span<const ToneParams> notes, f32 pitch_scale) {
    if (impl_ == nullptr || impl_->stream == nullptr || notes.empty()) {
        return;
    }
    const f32 safe_pitch =
        std::isfinite(pitch_scale) ? std::clamp(pitch_scale, 0.125F, 8.0F) : 1.0F;

    SDL_LockAudioStream(impl_->stream);
    if (!impl_->muted) {
        for (const ToneParams& raw : notes) {
            enqueue_voice_locked(impl_->voices, raw, safe_pitch);
        }
    }
    SDL_UnlockAudioStream(impl_->stream);
}

void AudioDevice::set_ambient_noise(const AmbientNoiseParams& params) noexcept {
    if (impl_ == nullptr) {
        return;
    }
    if (impl_->stream != nullptr) {
        SDL_LockAudioStream(impl_->stream);
        configure_ambient_state(impl_->ambient, params, kSampleRate);
        SDL_UnlockAudioStream(impl_->stream);
    } else {
        configure_ambient_state(impl_->ambient, params, kSampleRate);
    }
}

void AudioDevice::synthesize_tone_samples(const ToneParams& params, u32 sample_rate,
                                          f32* out_samples, usize sample_count) noexcept {
    if (out_samples == nullptr || sample_count == 0U) {
        return;
    }
    SynthVoice voice{};
    if (!make_synth_voice(params, 1.0F, sample_rate, voice)) {
        for (usize i = 0U; i < sample_count; ++i) {
            out_samples[i] = 0.0F;
        }
        return;
    }

    for (usize i = 0U; i < sample_count; ++i) {
        out_samples[i] = std::clamp(sample_voice(voice, sample_rate), -1.0F, 1.0F);
    }
}

void AudioDevice::synthesize_ambient_samples(const AmbientNoiseParams& params, u32 sample_rate,
                                             f32* out_samples, usize sample_count) noexcept {
    if (out_samples == nullptr || sample_count == 0U) {
        return;
    }
    if (sample_rate == 0U || params.volume <= 0.0F) {
        for (usize i = 0U; i < sample_count; ++i) {
            out_samples[i] = 0.0F;
        }
        return;
    }

    AmbientNoiseState state{};
    configure_ambient_state(state, params, sample_rate);
    state.current_gain = state.target_gain;

    // Warm up pinking and band-shaping filter states so output starts in steady state.
    for (usize i = 0U; i < 128U; ++i) {
        (void)sample_ambient(state);
    }

    for (usize i = 0U; i < sample_count; ++i) {
        out_samples[i] = std::clamp(sample_ambient(state), -1.0F, 1.0F);
    }
}

}  // namespace wope
