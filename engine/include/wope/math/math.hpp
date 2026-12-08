#pragma once

/**
 * @file math.hpp
 * @brief Minimal math POD placeholders for transforms, cameras, and rendering.
 *
 * TODO(Phase 1): Implement vector/matrix operations or alias to GLM (glm::vec3, glm::quat, glm::mat4).
 */

#include "wope/core/types.hpp"

namespace wope {

struct Vec2 {
    f32 x{0.0F};
    f32 y{0.0F};
};

struct Vec3 {
    f32 x{0.0F};
    f32 y{0.0F};
    f32 z{0.0F};
};

struct Vec4 {
    f32 x{0.0F};
    f32 y{0.0F};
    f32 z{0.0F};
    f32 w{0.0F};
};

struct Quat {
    f32 x{0.0F};
    f32 y{0.0F};
    f32 z{0.0F};
    f32 w{1.0F};
};

struct Mat4 {
    f32 elements[16]{
        1.0F, 0.0F, 0.0F, 0.0F,
        0.0F, 1.0F, 0.0F, 0.0F,
        0.0F, 0.0F, 1.0F, 0.0F,
        0.0F, 0.0F, 0.0F, 1.0F,
    };
};

}  // namespace wope
