#pragma once

/**
 * @file input_frame.hpp
 * @brief Compact rollback-ready PlayerInputFrame (4 bytes) and keyboard/gamepad InputActionMap.
 */

#include <algorithm>
#include <cmath>
#include <vector>

#include "wope/core/types.hpp"
#include "wope/math/math.hpp"
#include "wope/platform/input.hpp"

namespace wope {

[[nodiscard]] constexpr i8 quantize_axis(f32 value) noexcept {
    const f32 clamped = value < -1.0F ? -1.0F : (value > 1.0F ? 1.0F : value);
    const f32 scaled = clamped * 127.0F;
    const i32 rounded =
        static_cast<i32>(scaled >= 0.0F ? (scaled + 0.5F) : (scaled - 0.5F));
    return static_cast<i8>(rounded < -127 ? -127 : (rounded > 127 ? 127 : rounded));
}

/// Fixed-size 4-byte per-player input packet suitable for local, bot, and rollback network peers.
struct PlayerInputFrame {
    u16 buttons{0U};
    i8 move_x{0};  // Quantized [-127, 127]
    i8 move_y{0};  // Quantized [-127, 127]

    [[nodiscard]] constexpr bool has_button(u16 mask) const noexcept {
        return (buttons & mask) != 0U;
    }

    [[nodiscard]] constexpr Vec2 move_vec() const noexcept {
        return Vec2{static_cast<f32>(move_x) / 127.0F, static_cast<f32>(move_y) / 127.0F};
    }

    [[nodiscard]] constexpr bool operator==(const PlayerInputFrame&) const noexcept = default;
};

static_assert(sizeof(PlayerInputFrame) == 4U,
              "PlayerInputFrame must be 4 bytes for compact rollback wire packets");

struct ActionBinding {
    u16 button_mask{0U};
    KeyCode primary_key{KeyCode::Unknown};
    KeyCode secondary_key{KeyCode::Unknown};
    GamepadButton primary_gamepad{GamepadButton::Unknown};
    GamepadButton secondary_gamepad{GamepadButton::Unknown};
};

class InputActionMap {
public:
    KeyCode move_up_primary{KeyCode::W};
    KeyCode move_up_secondary{KeyCode::Up};
    KeyCode move_down_primary{KeyCode::S};
    KeyCode move_down_secondary{KeyCode::Down};
    KeyCode move_left_primary{KeyCode::A};
    KeyCode move_left_secondary{KeyCode::Left};
    KeyCode move_right_primary{KeyCode::D};
    KeyCode move_right_secondary{KeyCode::Right};
    f32 stick_deadzone{0.20F};

    void bind_action(ActionBinding binding) { bindings_.push_back(binding); }
    void clear_bindings() { bindings_.clear(); }

    [[nodiscard]] PlayerInputFrame sample(const Input& input, u32 gamepad_slot,
                                          bool include_keyboard = true) const noexcept {
        PlayerInputFrame frame{};

        f32 mx = 0.0F;
        f32 my = 0.0F;

        if (include_keyboard) {
            if (input.is_key_down(move_left_primary) || input.is_key_down(move_left_secondary)) {
                mx -= 1.0F;
            }
            if (input.is_key_down(move_right_primary) || input.is_key_down(move_right_secondary)) {
                mx += 1.0F;
            }
            if (input.is_key_down(move_up_primary) || input.is_key_down(move_up_secondary)) {
                my -= 1.0F;
            }
            if (input.is_key_down(move_down_primary) || input.is_key_down(move_down_secondary)) {
                my += 1.0F;
            }
        }

        if (input.is_gamepad_connected(gamepad_slot)) {
            if (input.is_gamepad_down(gamepad_slot, GamepadButton::DPadLeft)) {
                mx -= 1.0F;
            }
            if (input.is_gamepad_down(gamepad_slot, GamepadButton::DPadRight)) {
                mx += 1.0F;
            }
            if (input.is_gamepad_down(gamepad_slot, GamepadButton::DPadUp)) {
                my -= 1.0F;
            }
            if (input.is_gamepad_down(gamepad_slot, GamepadButton::DPadDown)) {
                my += 1.0F;
            }

            const Vec2 stick = input.gamepad_left_stick(gamepad_slot, stick_deadzone);
            if (std::abs(stick.x) > std::abs(mx)) {
                mx = stick.x;
            }
            if (std::abs(stick.y) > std::abs(my)) {
                my = stick.y;
            }
        }

        const f32 len = std::sqrt(mx * mx + my * my);
        if (len > 1.0F) {
            mx /= len;
            my /= len;
        }
        frame.move_x = quantize_axis(mx);
        frame.move_y = quantize_axis(my);

        for (const auto& b : bindings_) {
            bool active = false;
            if (include_keyboard) {
                active = input.is_key_down(b.primary_key) || input.is_key_down(b.secondary_key);
            }
            if (!active && input.is_gamepad_connected(gamepad_slot)) {
                active = input.is_gamepad_down(gamepad_slot, b.primary_gamepad) ||
                         input.is_gamepad_down(gamepad_slot, b.secondary_gamepad);
            }
            if (active) {
                frame.buttons = static_cast<u16>(frame.buttons | b.button_mask);
            }
        }

        return frame;
    }

private:
    std::vector<ActionBinding> bindings_{};
};

}  // namespace wope
