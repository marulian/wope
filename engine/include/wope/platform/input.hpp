#pragma once

/**
 * @file input.hpp
 * @brief Input state query boundary over SDL3 keyboard, mouse wheel, and 4-slot gamepad events.
 */

#include <array>

#include "wope/core/types.hpp"
#include "wope/math/math.hpp"

namespace wope {

inline constexpr u32 kMaxGamepads = 4U;

enum class KeyCode : u16 {
    Unknown = 0,
    Up,
    Down,
    Left,
    Right,
    W,
    A,
    S,
    D,
    Space,
    Enter,
    Escape,
    Z,
    X,
    P,
    B,
    F1,
    R,
    Equals,
    Minus,
    Num0,
    KpPlus,
    KpMinus,
    C,
    E,
    Q,
    F,
    K,
    M,
    Tab,
    LeftShift,
    RightShift,
    LeftCtrl,
    Num1,
    Num2,
    Num3,
    Num4,
    Count
};

enum class GamepadButton : u16 {
    Unknown = 0,
    South,
    East,
    West,
    North,
    Back,
    Guide,
    Start,
    LeftStick,
    RightStick,
    LeftShoulder,
    RightShoulder,
    DPadUp,
    DPadDown,
    DPadLeft,
    DPadRight,
    Count
};

enum class GamepadAxis : u8 {
    LeftX = 0,
    LeftY,
    RightX,
    RightY,
    LeftTrigger,
    RightTrigger,
    Count
};

struct GamepadConnectedEvent {
    u32 slot{0U};
};

struct GamepadDisconnectedEvent {
    u32 slot{0U};
};

class Input : NonCopyable {
public:
    Input() = default;
    ~Input() = default;

    void begin_frame();

    // Keyboard & scroll state
    void set_key_state(KeyCode key, bool down) noexcept;
    void add_scroll_delta(f32 delta) noexcept;

    [[nodiscard]] bool is_key_down(KeyCode key) const noexcept;
    [[nodiscard]] bool is_key_pressed(KeyCode key) const noexcept;
    [[nodiscard]] bool is_key_released(KeyCode key) const noexcept;
    [[nodiscard]] f32 scroll_delta() const noexcept { return scroll_delta_; }

    // 4-slot gamepad state
    void set_gamepad_connected(u32 slot, bool connected) noexcept;
    void set_gamepad_button(u32 slot, GamepadButton button, bool down) noexcept;
    void set_gamepad_axis(u32 slot, GamepadAxis axis, f32 value) noexcept;

    [[nodiscard]] bool is_gamepad_connected(u32 slot) const noexcept;
    [[nodiscard]] u32 connected_gamepad_count() const noexcept;
    [[nodiscard]] bool is_gamepad_down(u32 slot, GamepadButton button) const noexcept;
    [[nodiscard]] bool is_gamepad_pressed(u32 slot, GamepadButton button) const noexcept;
    [[nodiscard]] bool is_gamepad_released(u32 slot, GamepadButton button) const noexcept;
    [[nodiscard]] f32 gamepad_axis_raw(u32 slot, GamepadAxis axis) const noexcept;
    [[nodiscard]] Vec2 gamepad_left_stick(u32 slot, f32 deadzone = 0.20F) const noexcept;
    [[nodiscard]] Vec2 gamepad_right_stick(u32 slot, f32 deadzone = 0.20F) const noexcept;
    [[nodiscard]] f32 gamepad_trigger(u32 slot, bool right, f32 deadzone = 0.05F) const noexcept;

private:
    static constexpr usize kKeyCount = static_cast<usize>(KeyCode::Count);
    static constexpr usize kGamepadButtonCount = static_cast<usize>(GamepadButton::Count);
    static constexpr usize kGamepadAxisCount = static_cast<usize>(GamepadAxis::Count);

    struct GamepadState {
        bool connected{false};
        std::array<bool, kGamepadButtonCount> current_buttons{};
        std::array<bool, kGamepadButtonCount> previous_buttons{};
        std::array<f32, kGamepadAxisCount> axes{};
    };

    std::array<bool, kKeyCount> current_{};
    std::array<bool, kKeyCount> previous_{};
    f32 scroll_delta_{0.0F};
    std::array<GamepadState, kMaxGamepads> gamepads_{};
};

}  // namespace wope
