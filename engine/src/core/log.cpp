#include "wope/core/log.hpp"

#include <SDL3/SDL_log.h>

#include <string>

namespace wope {

namespace {

SDL_LogPriority to_sdl_priority(LogLevel level) noexcept {
    switch (level) {
        case LogLevel::Trace:
            return SDL_LOG_PRIORITY_TRACE;
        case LogLevel::Debug:
            return SDL_LOG_PRIORITY_DEBUG;
        case LogLevel::Info:
            return SDL_LOG_PRIORITY_INFO;
        case LogLevel::Warn:
            return SDL_LOG_PRIORITY_WARN;
        case LogLevel::Error:
            return SDL_LOG_PRIORITY_ERROR;
        case LogLevel::Critical:
            return SDL_LOG_PRIORITY_CRITICAL;
    }
    return SDL_LOG_PRIORITY_INFO;
}

}  // namespace

void Log::set_level(LogLevel level) {
    SDL_SetLogPriority(SDL_LOG_CATEGORY_APPLICATION, to_sdl_priority(level));
}

void Log::write(LogLevel level, std::string_view category, std::string_view message) {
    const std::string cat{category};
    const std::string msg{message};
    SDL_LogMessage(SDL_LOG_CATEGORY_APPLICATION, to_sdl_priority(level), "[%s] %s", cat.c_str(),
                   msg.c_str());
}

}  // namespace wope
