#include "wope/audio/audio_device.hpp"

namespace wope {

AudioDevice::~AudioDevice() {
    shutdown();
}

bool AudioDevice::initialize() {
    // TODO(Phase 4): Initialize SDL_INIT_AUDIO and open default playback device.
    return true;
}

void AudioDevice::shutdown() {
    // TODO(Phase 4): Close SDL audio device and free streams.
}

}  // namespace wope
