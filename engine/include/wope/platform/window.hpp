#pragma once

/**
 * @file window.hpp
 * @brief Platform window abstraction encapsulating SDL3 window management.
 */

#include <memory>
#include <string>

#include "wope/core/types.hpp"

namespace wope {

class Input;

struct WindowConfig {
    std::string title{"WOPE Window"};
    u32 width{1280};
    u32 height{720};
    bool resizable{true};
    bool vsync{true};
};

class Window : NonCopyable {
public:
    explicit Window(WindowConfig config = {});
    ~Window();

    [[nodiscard]] bool is_open() const noexcept { return open_; }
    [[nodiscard]] u32 width() const noexcept { return config_.width; }
    [[nodiscard]] u32 height() const noexcept { return config_.height; }
    [[nodiscard]] void* native_handle() const noexcept;

    void poll_events();
    void poll_events(Input& input);
    void close() noexcept { open_ = false; }

private:
    struct Impl;
    std::unique_ptr<Impl> impl_{};
    WindowConfig config_{};
    bool open_{false};
};

}  // namespace wope
