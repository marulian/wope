#pragma once

/**
 * @file input.hpp
 * @brief Input state query boundary over SDL3 keyboard events.
 */

#include <array>

#include "wope/core/types.hpp"

namespace wope {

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
    Count
};

class Input : NonCopyable {
public:
    Input() = default;
    ~Input() = default;

    void begin_frame();
    void set_key_state(KeyCode key, bool down) noexcept;
    void add_scroll_delta(f32 delta) noexcept;

    [[nodiscard]] bool is_key_down(KeyCode key) const noexcept;
    [[nodiscard]] bool is_key_pressed(KeyCode key) const noexcept;
    [[nodiscard]] bool is_key_released(KeyCode key) const noexcept;
    [[nodiscard]] f32 scroll_delta() const noexcept { return scroll_delta_; }

private:
    static constexpr usize kKeyCount = static_cast<usize>(KeyCode::Count);
    std::array<bool, kKeyCount> current_{};
    std::array<bool, kKeyCount> previous_{};
    f32 scroll_delta_{0.0F};
};

}  // namespace wope
