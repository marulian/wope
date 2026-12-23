#pragma once

/**
 * @file online_controller.hpp
 * @brief Reusable game-agnostic rollback lobby, match lifecycle, frame pacing, and UI status bridge.
 */

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "wope/core/rng.hpp"
#include "wope/core/types.hpp"
#include "wope/net/rollback_session.hpp"
#include "wope/net/session_manager.hpp"
#include "wope/net/simulation.hpp"
#include "wope/net/web_transport.hpp"
#include "wope/platform/input_frame.hpp"

namespace wope::net {

struct OnlineMatchInfo {
    u64 match_seed{0ULL};
    u32 stage_id{0U};
    u32 mode_flags{0U};
    RollbackConfig rollback_config{};
};

struct OnlineCallbacks {
    std::function<void(u32 stage_id, u32 mode_flags, bool is_rematch)> on_enter_lobby{};
    std::function<void(u32 stage_id, u32 mode_flags)> on_stage_changed{};
    std::function<void(const OnlineMatchInfo& match)> on_start_match{};
    std::function<void(bool disconnected, JoinRejectReason reason)> on_leave_room{};
    std::function<void(u32 player_slot)> on_peer_disconnected{};
};

class OnlineController {
public:
    OnlineController(WebTransport& transport, ISimulation& sim,
                     SessionConfig session_config = {}, OnlineCallbacks callbacks = {});

    void set_callbacks(OnlineCallbacks callbacks);
    void seed_match_rng(u64 seed) noexcept { seed_rng_ = DeterministicRng{seed}; }

    bool host_room(std::string_view room_code, u32 initial_stage_id = 0U, u32 mode_flags = 0U);
    bool join_room(PeerId host_peer, std::string_view room_code);
    void set_local_ready(bool ready);
    void toggle_local_ready();
    void select_stage(u32 stage_id, u32 mode_flags = 0U);
    bool start_match(u64 match_seed = 0ULL);
    bool return_to_lobby();
    void leave_room();

    void update(f32 dt, u32 app_phase = 0U, u32 fallback_tick = 0U);
    bool fixed_step(const PlayerInputFrame& local_input, f32 fixed_dt = 1.0F / 60.0F);
    void shutdown();

    [[nodiscard]] bool is_active() const noexcept;
    [[nodiscard]] bool is_in_lobby() const noexcept;
    [[nodiscard]] bool is_in_game() const noexcept;
    [[nodiscard]] bool is_host() const noexcept;
    [[nodiscard]] u32 local_slot() const noexcept;
    [[nodiscard]] u32 stage_id() const noexcept;
    [[nodiscard]] u32 mode_flags() const noexcept;
    [[nodiscard]] u32 max_peer_rtt_ms() const noexcept;
    [[nodiscard]] const SessionManager* session() const noexcept { return session_.get(); }
    [[nodiscard]] const RollbackSession* rollback() const noexcept { return rollback_.get(); }
    [[nodiscard]] std::string build_status_json(u32 app_phase = 0U, u32 fallback_tick = 0U) const;
    [[nodiscard]] static std::string sanitize_room_code(const std::array<char, 4>& code);

private:
    void poll_ui_commands();
    void publish_status(u32 app_phase, u32 fallback_tick);
    void handle_return_to_lobby_local(u32 stage_id, u32 mode_flags);

    WebTransport& transport_;
    ISimulation& sim_;
    SessionConfig session_config_{};
    OnlineCallbacks callbacks_{};

    std::unique_ptr<SessionManager> session_{};
    std::unique_ptr<RollbackSession> rollback_{};
    std::vector<WebNetCommand> ui_cmds_{};
    DeterministicRng seed_rng_{0xF1C4002026ULL};

    bool match_started_{false};
    u8 notified_disconnect_mask_{0U};
    u32 last_stage_id_{0U};
    u32 last_mode_flags_{0U};
    f32 status_publish_timer_{0.0F};
    u32 pace_skip_counter_{0U};
};

}  // namespace wope::net
