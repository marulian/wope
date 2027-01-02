#include "wope/platform/input.hpp"

#include <algorithm>
#include <cmath>

namespace wope {

namespace {

[[nodiscard]] constexpr usize key_index(KeyCode key) noexcept {
    const auto idx = static_cast<usize>(key);
    return idx < static_cast<usize>(KeyCode::Count) ? idx : 0U;
}

[[nodiscard]] constexpr usize gamepad_button_index(GamepadButton button) noexcept {
    const auto idx = static_cast<usize>(button);
    return idx < static_cast<usize>(GamepadButton::Count) ? idx : 0U;
}

[[nodiscard]] constexpr usize gamepad_axis_index(GamepadAxis axis) noexcept {
    const auto idx = static_cast<usize>(axis);
    return idx < static_cast<usize>(GamepadAxis::Count) ? idx : 0U;
}

[[nodiscard]] Vec2 apply_radial_deadzone(Vec2 raw, f32 deadzone) noexcept {
    const f32 dz = std::clamp(deadzone, 0.0F, 0.99F);
    const f32 len = std::sqrt(raw.x * raw.x + raw.y * raw.y);
    if (len <= dz || len <= 0.00001F) {
        return Vec2{0.0F, 0.0F};
    }

    const f32 scaled_len = std::min(1.0F, (len - dz) / (1.0F - dz));
    const f32 scale = scaled_len / len;
    return Vec2{raw.x * scale, raw.y * scale};
}

}  // namespace

void Input::begin_frame() {
    previous_ = current_;
    mouse_previous_ = mouse_current_;
    scroll_delta_ = 0.0F;
    for (auto& pad : gamepads_) {
        pad.previous_buttons = pad.current_buttons;
    }
}

void Input::consume_fixed_tick() noexcept {
    fixed_pressed_.fill(false);
    fixed_released_.fill(false);
    mouse_fixed_pressed_.fill(false);
    mouse_fixed_released_.fill(false);
    fixed_scroll_delta_ = 0.0F;
    for (auto& pad : gamepads_) {
        pad.fixed_pressed.fill(false);
        pad.fixed_released.fill(false);
    }
}

void Input::clear() noexcept {
    current_.fill(false);
    previous_.fill(false);
    fixed_pressed_.fill(false);
    fixed_released_.fill(false);
    mouse_current_.fill(false);
    mouse_previous_.fill(false);
    mouse_fixed_pressed_.fill(false);
    mouse_fixed_released_.fill(false);
    mouse_position_ = Vec2{0.0F, 0.0F};
    has_mouse_position_ = false;
    virtual_left_stick_ = Vec2{0.0F, 0.0F};
    scroll_delta_ = 0.0F;
    fixed_scroll_delta_ = 0.0F;
    for (auto& pad : gamepads_) {
        pad.current_buttons.fill(false);
        pad.previous_buttons.fill(false);
        pad.fixed_pressed.fill(false);
        pad.fixed_released.fill(false);
        pad.axes.fill(0.0F);
    }
}

void Input::add_scroll_delta(f32 delta) noexcept {
    scroll_delta_ += delta;
    fixed_scroll_delta_ += delta;
}

void Input::set_key_state(KeyCode key, bool down) noexcept {
    const usize idx = key_index(key);
    if (idx != 0U) {
        const bool was_down = current_[idx];
        current_[idx] = down;
        if (down && !was_down) {
            fixed_pressed_[idx] = true;
        } else if (!down && was_down) {
            fixed_released_[idx] = true;
        }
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

bool Input::is_key_pressed_fixed(KeyCode key) const noexcept {
    const usize idx = key_index(key);
    return idx != 0U && fixed_pressed_[idx];
}

bool Input::is_key_released_fixed(KeyCode key) const noexcept {
    const usize idx = key_index(key);
    return idx != 0U && fixed_released_[idx];
}

void Input::set_mouse_position(Vec2 position) noexcept {
    if (!std::isfinite(position.x) || !std::isfinite(position.y)) {
        return;
    }
    mouse_position_ = position;
    has_mouse_position_ = true;
}

void Input::set_mouse_button(MouseButton button, bool down) noexcept {
    const auto idx = static_cast<usize>(button);
    if (idx < kMouseButtonCount) {
        const bool was_down = mouse_current_[idx];
        mouse_current_[idx] = down;
        if (down && !was_down) {
            mouse_fixed_pressed_[idx] = true;
        } else if (!down && was_down) {
            mouse_fixed_released_[idx] = true;
        }
    }
}

bool Input::is_mouse_down(MouseButton button) const noexcept {
    const auto idx = static_cast<usize>(button);
    return idx < kMouseButtonCount && mouse_current_[idx];
}

bool Input::is_mouse_pressed(MouseButton button) const noexcept {
    const auto idx = static_cast<usize>(button);
    return idx < kMouseButtonCount && mouse_current_[idx] && !mouse_previous_[idx];
}

bool Input::is_mouse_released(MouseButton button) const noexcept {
    const auto idx = static_cast<usize>(button);
    return idx < kMouseButtonCount && !mouse_current_[idx] && mouse_previous_[idx];
}

bool Input::is_mouse_pressed_fixed(MouseButton button) const noexcept {
    const auto idx = static_cast<usize>(button);
    return idx < kMouseButtonCount && mouse_fixed_pressed_[idx];
}

bool Input::is_mouse_released_fixed(MouseButton button) const noexcept {
    const auto idx = static_cast<usize>(button);
    return idx < kMouseButtonCount && mouse_fixed_released_[idx];
}

void Input::set_gamepad_connected(u32 slot, bool connected) noexcept {
    if (slot >= kMaxGamepads) {
        return;
    }
    auto& pad = gamepads_[slot];
    pad.connected = connected;
    if (!connected) {
        pad.current_buttons.fill(false);
        pad.previous_buttons.fill(false);
        pad.fixed_pressed.fill(false);
        pad.fixed_released.fill(false);
        pad.axes.fill(0.0F);
    }
}

void Input::set_gamepad_button(u32 slot, GamepadButton button, bool down) noexcept {
    if (slot >= kMaxGamepads) {
        return;
    }
    const usize idx = gamepad_button_index(button);
    if (idx != 0U) {
        auto& pad = gamepads_[slot];
        const bool was_down = pad.current_buttons[idx];
        pad.current_buttons[idx] = down;
        if (down && !was_down) {
            pad.fixed_pressed[idx] = true;
        } else if (!down && was_down) {
            pad.fixed_released[idx] = true;
        }
    }
}

void Input::set_gamepad_axis(u32 slot, GamepadAxis axis, f32 value) noexcept {
    if (slot >= kMaxGamepads) {
        return;
    }
    const usize idx = gamepad_axis_index(axis);
    if (axis == GamepadAxis::LeftTrigger || axis == GamepadAxis::RightTrigger) {
        gamepads_[slot].axes[idx] = std::clamp(value, 0.0F, 1.0F);
    } else {
        gamepads_[slot].axes[idx] = std::clamp(value, -1.0F, 1.0F);
    }
}

bool Input::is_gamepad_connected(u32 slot) const noexcept {
    return slot < kMaxGamepads && gamepads_[slot].connected;
}

u32 Input::connected_gamepad_count() const noexcept {
    u32 count = 0U;
    for (const auto& pad : gamepads_) {
        if (pad.connected) {
            ++count;
        }
    }
    return count;
}

bool Input::is_gamepad_down(u32 slot, GamepadButton button) const noexcept {
    if (slot >= kMaxGamepads || !gamepads_[slot].connected) {
        return false;
    }
    const usize idx = gamepad_button_index(button);
    return idx != 0U && gamepads_[slot].current_buttons[idx];
}

bool Input::is_gamepad_pressed(u32 slot, GamepadButton button) const noexcept {
    if (slot >= kMaxGamepads || !gamepads_[slot].connected) {
        return false;
    }
    const usize idx = gamepad_button_index(button);
    return idx != 0U && gamepads_[slot].current_buttons[idx] && !gamepads_[slot].previous_buttons[idx];
}

bool Input::is_gamepad_released(u32 slot, GamepadButton button) const noexcept {
    if (slot >= kMaxGamepads || !gamepads_[slot].connected) {
        return false;
    }
    const usize idx = gamepad_button_index(button);
    return idx != 0U && !gamepads_[slot].current_buttons[idx] && gamepads_[slot].previous_buttons[idx];
}

bool Input::is_gamepad_pressed_fixed(u32 slot, GamepadButton button) const noexcept {
    if (slot >= kMaxGamepads || !gamepads_[slot].connected) {
        return false;
    }
    const usize idx = gamepad_button_index(button);
    return idx != 0U && gamepads_[slot].fixed_pressed[idx];
}

bool Input::is_gamepad_released_fixed(u32 slot, GamepadButton button) const noexcept {
    if (slot >= kMaxGamepads || !gamepads_[slot].connected) {
        return false;
    }
    const usize idx = gamepad_button_index(button);
    return idx != 0U && gamepads_[slot].fixed_released[idx];
}

f32 Input::gamepad_axis_raw(u32 slot, GamepadAxis axis) const noexcept {
    if (slot >= kMaxGamepads || !gamepads_[slot].connected) {
        return 0.0F;
    }
    return gamepads_[slot].axes[gamepad_axis_index(axis)];
}

void Input::set_virtual_left_stick(Vec2 stick) noexcept {
    if (!std::isfinite(stick.x) || !std::isfinite(stick.y)) {
        virtual_left_stick_ = Vec2{0.0F, 0.0F};
        return;
    }
    const f32 len_sq = stick.x * stick.x + stick.y * stick.y;
    if (len_sq > 1.0F) {
        const f32 inv_len = 1.0F / std::sqrt(len_sq);
        virtual_left_stick_ = Vec2{stick.x * inv_len, stick.y * inv_len};
    } else {
        virtual_left_stick_ = stick;
    }
}

Vec2 Input::gamepad_left_stick(u32 slot, f32 deadzone) const noexcept {
    if (slot < kMaxGamepads && gamepads_[slot].connected) {
        const auto& axes = gamepads_[slot].axes;
        const Vec2 physical = apply_radial_deadzone(
            Vec2{axes[gamepad_axis_index(GamepadAxis::LeftX)],
                 axes[gamepad_axis_index(GamepadAxis::LeftY)]},
            deadzone);
        if (physical.x != 0.0F || physical.y != 0.0F) {
            return physical;
        }
    }
    if (slot == 0U) {
        return virtual_left_stick_;
    }
    return Vec2{0.0F, 0.0F};
}

Vec2 Input::gamepad_right_stick(u32 slot, f32 deadzone) const noexcept {
    if (slot >= kMaxGamepads || !gamepads_[slot].connected) {
        return Vec2{0.0F, 0.0F};
    }
    const auto& axes = gamepads_[slot].axes;
    return apply_radial_deadzone(
        Vec2{axes[gamepad_axis_index(GamepadAxis::RightX)],
             axes[gamepad_axis_index(GamepadAxis::RightY)]},
        deadzone);
}

f32 Input::gamepad_trigger(u32 slot, bool right, f32 deadzone) const noexcept {
    if (slot >= kMaxGamepads || !gamepads_[slot].connected) {
        return 0.0F;
    }
    const f32 dz = std::clamp(deadzone, 0.0F, 0.99F);
    const f32 raw = gamepad_axis_raw(slot, right ? GamepadAxis::RightTrigger : GamepadAxis::LeftTrigger);
    if (raw <= dz) {
        return 0.0F;
    }
    return std::min(1.0F, (raw - dz) / (1.0F - dz));
}

MenuNavState sample_menu_input(const Input& input, u32 gamepad_slot) noexcept {
    return MenuNavState{
        .up = input.is_key_pressed(KeyCode::Up) || input.is_key_pressed(KeyCode::W) ||
              input.is_gamepad_pressed(gamepad_slot, GamepadButton::DPadUp),
        .down = input.is_key_pressed(KeyCode::Down) || input.is_key_pressed(KeyCode::S) ||
                input.is_gamepad_pressed(gamepad_slot, GamepadButton::DPadDown),
        .left = input.is_key_pressed(KeyCode::Left) || input.is_key_pressed(KeyCode::A) ||
                input.is_gamepad_pressed(gamepad_slot, GamepadButton::DPadLeft),
        .right = input.is_key_pressed(KeyCode::Right) || input.is_key_pressed(KeyCode::D) ||
                 input.is_gamepad_pressed(gamepad_slot, GamepadButton::DPadRight),
        .confirm = input.is_key_pressed(KeyCode::Enter) || input.is_key_pressed(KeyCode::Space) ||
                   input.is_key_pressed(KeyCode::Z) ||
                   input.is_gamepad_pressed(gamepad_slot, GamepadButton::South),
        .cancel = input.is_key_pressed(KeyCode::Escape) || input.is_key_pressed(KeyCode::X) ||
                  input.is_gamepad_pressed(gamepad_slot, GamepadButton::East),
        .pause = input.is_key_pressed(KeyCode::P) || input.is_key_pressed(KeyCode::Escape) ||
                 input.is_gamepad_pressed(gamepad_slot, GamepadButton::Start),
    };
}

}  // namespace wope
