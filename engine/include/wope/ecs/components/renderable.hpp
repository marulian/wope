#pragma once

/**
 * @file renderable.hpp
 * @brief Renderable ECS component referencing opaque GPU resource handles.
 */

#include "wope/core/types.hpp"
#include "wope/renderer/render_types.hpp"

namespace wope::components {

struct RenderableComponent {
    MeshHandle mesh{};
    MaterialHandle material{};
    TextureHandle texture{};
    bool visible{true};
    u32 render_layer{0};
};

}  // namespace wope::components
