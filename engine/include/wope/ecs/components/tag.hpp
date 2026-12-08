#pragma once

/**
 * @file tag.hpp
 * @brief Naming and marker tag components for EnTT entities.
 */

#include <string>

namespace wope::components {

struct TagComponent {
    std::string name{"Entity"};
};

/// Empty tag component; EnTT optimizes empty types as zero-size marker pools.
struct DisabledTag {};

}  // namespace wope::components
