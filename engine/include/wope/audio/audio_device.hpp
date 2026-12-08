#pragma once

/**
 * @file audio_device.hpp
 * @brief Audio subsystem boundary planned around SDL3 audio streams.
 *
 * TODO(Phase 4): Wrap SDL_AudioStream / SDL_AudioDeviceID and integrate with AudioSource components.
 */

#include "wope/core/types.hpp"

namespace wope {

class AudioDevice : NonCopyable {
public:
    AudioDevice() = default;
    ~AudioDevice();

    bool initialize();
    void shutdown();
};

}  // namespace wope
