#pragma once

/**
 * @file log.hpp
 * @brief Engine logging facade.
 *
 * TODO(Phase 1): Implement Log methods in core/log.cpp wrapping SDL_Log / SDL_LogPriority.
 */

#include <string_view>

namespace wope {

enum class LogLevel {
    Trace,
    Debug,
    Info,
    Warn,
    Error,
    Critical
};

class Log {
public:
    static void set_level(LogLevel level);
    static void write(LogLevel level, std::string_view category, std::string_view message);
};

}  // namespace wope
