#include "wope/platform/input.hpp"

namespace wope {

namespace {

[[nodiscard]] constexpr usize key_index(KeyCode key) noexcept {
    const auto idx = static_cast<usize>(key);
    return idx < static_cast<usize>(KeyCode::Count) ? idx : 0U;
}

}  // namespace

void Input::begin_frame() {
    previous_ = current_;
    scroll_delta_ = 0.0F;
}

void Input::add_scroll_delta(f32 delta) noexcept {
    scroll_delta_ += delta;
}

void Input::set_key_state(KeyCode key, bool down) noexcept {
    const usize idx = key_index(key);
    if (idx != 0U) {
        current_[idx] = down;
    }
}

bool Input::is_key_down(KeyCode key) const noexcept {
    const usize idx = key_index(key);
    return idx != 0U && current_[idx];
}

bool Input::is_key_pressed(KeyCode key) const noexcept {
    const usize idx = key_index(key);
    return idx != 0U && current_[idx] && !previous_[idx];
}

bool Input::is_key_released(KeyCode key) const noexcept {
    const usize idx = key_index(key);
    return idx != 0U && !current_[idx] && previous_[idx];
}

}  // namespace wope
