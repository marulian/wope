#include "wope/renderer/bitmap_font.hpp"

#include <algorithm>
#include <array>

#include "wope/renderer/renderer.hpp"

namespace wope {

namespace {

// Each glyph is 3 columns wide x 5 rows tall, stored as 5 rows of 3-bit masks (MSB = left pixel).
using Glyph3x5 = std::array<u8, 5>;

[[nodiscard]] constexpr Glyph3x5 lookup_glyph(char raw_ch) noexcept {
    char ch = raw_ch;
    if (ch >= 'a' && ch <= 'z') {
        ch = static_cast<char>(ch - ('a' - 'A'));
    }

    switch (ch) {
        case 'A': return {0b010, 0b101, 0b111, 0b101, 0b101};
        case 'B': return {0b110, 0b101, 0b110, 0b101, 0b110};
        case 'C': return {0b011, 0b100, 0b100, 0b100, 0b011};
        case 'D': return {0b110, 0b101, 0b101, 0b101, 0b110};
        case 'E': return {0b111, 0b100, 0b110, 0b100, 0b111};
        case 'F': return {0b111, 0b100, 0b110, 0b100, 0b100};
        case 'G': return {0b011, 0b100, 0b101, 0b101, 0b011};
        case 'H': return {0b101, 0b101, 0b111, 0b101, 0b101};
        case 'I': return {0b111, 0b010, 0b010, 0b010, 0b111};
        case 'J': return {0b001, 0b001, 0b001, 0b101, 0b010};
        case 'K': return {0b101, 0b101, 0b110, 0b101, 0b101};
        case 'L': return {0b100, 0b100, 0b100, 0b100, 0b111};
        case 'M': return {0b101, 0b111, 0b111, 0b101, 0b101};
        case 'N': return {0b111, 0b101, 0b101, 0b101, 0b101};
        case 'O': return {0b010, 0b101, 0b101, 0b101, 0b010};
        case 'P': return {0b110, 0b101, 0b110, 0b100, 0b100};
        case 'Q': return {0b010, 0b101, 0b101, 0b111, 0b011};
        case 'R': return {0b110, 0b101, 0b110, 0b101, 0b101};
        case 'S': return {0b011, 0b100, 0b010, 0b001, 0b110};
        case 'T': return {0b111, 0b010, 0b010, 0b010, 0b010};
        case 'U': return {0b101, 0b101, 0b101, 0b101, 0b111};
        case 'V': return {0b101, 0b101, 0b101, 0b101, 0b010};
        case 'W': return {0b101, 0b101, 0b111, 0b111, 0b101};
        case 'X': return {0b101, 0b101, 0b010, 0b101, 0b101};
        case 'Y': return {0b101, 0b101, 0b010, 0b010, 0b010};
        case 'Z': return {0b111, 0b001, 0b010, 0b100, 0b111};
        case '0': return {0b111, 0b101, 0b101, 0b101, 0b111};
        case '1': return {0b010, 0b110, 0b010, 0b010, 0b111};
        case '2': return {0b111, 0b001, 0b111, 0b100, 0b111};
        case '3': return {0b111, 0b001, 0b011, 0b001, 0b111};
        case '4': return {0b101, 0b101, 0b111, 0b001, 0b001};
        case '5': return {0b111, 0b100, 0b111, 0b001, 0b111};
        case '6': return {0b111, 0b100, 0b111, 0b101, 0b111};
        case '7': return {0b111, 0b001, 0b001, 0b010, 0b010};
        case '8': return {0b111, 0b101, 0b111, 0b101, 0b111};
        case '9': return {0b111, 0b101, 0b111, 0b001, 0b111};
        case ':': return {0b000, 0b010, 0b000, 0b010, 0b000};
        case '-': return {0b000, 0b000, 0b111, 0b000, 0b000};
        case '/': return {0b001, 0b001, 0b010, 0b100, 0b100};
        case '.': return {0b000, 0b000, 0b000, 0b000, 0b010};
        case '!': return {0b010, 0b010, 0b010, 0b000, 0b010};
        case '?': return {0b110, 0b001, 0b010, 0b000, 0b010};
        case '+': return {0b000, 0b010, 0b111, 0b010, 0b000};
        case '%': return {0b101, 0b001, 0b010, 0b100, 0b101};
        case '(': return {0b001, 0b010, 0b010, 0b010, 0b001};
        case ')': return {0b100, 0b010, 0b010, 0b010, 0b100};
        case ',': return {0b000, 0b000, 0b000, 0b010, 0b100};
        case '_': return {0b000, 0b000, 0b000, 0b000, 0b111};
        case '#': return {0b101, 0b111, 0b101, 0b111, 0b101};
        case '=': return {0b000, 0b111, 0b000, 0b111, 0b000};
        case '*': return {0b101, 0b010, 0b111, 0b010, 0b101};
        case ' ':
        default:  return {0b000, 0b000, 0b000, 0b000, 0b000};
    }
}

}  // namespace

void draw_pixel_text(Renderer& renderer, Vec2 pos, std::string_view text, Color color, i32 scale) {
    const i32 s = std::max(1, scale);
    const f32 sf = static_cast<f32>(s);
    f32 cursor_x = pos.x;
    f32 cursor_y = pos.y;

    for (char ch : text) {
        if (ch == '\n') {
            cursor_x = pos.x;
            cursor_y += static_cast<f32>(6 * s);
            continue;
        }

        const Glyph3x5 glyph = lookup_glyph(ch);
        for (i32 row = 0; row < 5; ++row) {
            const u8 bits = glyph[static_cast<usize>(row)];
            for (i32 col = 0; col < 3; ++col) {
                if ((bits & static_cast<u8>(1U << (2 - col))) != 0U) {
                    renderer.draw_rect_filled(
                        RectF{
                            cursor_x + static_cast<f32>(col * s),
                            cursor_y + static_cast<f32>(row * s),
                            sf,
                            sf,
                        },
                        color);
                }
            }
        }
        cursor_x += static_cast<f32>(4 * s);
    }
}

Vec2 measure_pixel_text(std::string_view text, i32 scale) noexcept {
    if (text.empty()) {
        return Vec2{0.0F, 0.0F};
    }

    const i32 s = std::max(1, scale);
    i32 max_cols = 0;
    i32 cur_cols = 0;
    i32 lines = 1;

    for (char ch : text) {
        if (ch == '\n') {
            max_cols = std::max(max_cols, cur_cols);
            cur_cols = 0;
            ++lines;
        } else {
            ++cur_cols;
        }
    }
    max_cols = std::max(max_cols, cur_cols);

    const i32 width_px = max_cols > 0 ? (max_cols * 4 - 1) * s : 0;
    const i32 height_px = (lines * 6 - 1) * s;
    return Vec2{static_cast<f32>(width_px), static_cast<f32>(height_px)};
}

}  // namespace wope
