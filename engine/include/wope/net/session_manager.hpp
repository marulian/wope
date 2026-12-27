#pragma once

/**
 * @file session_manager.hpp
 * @brief Transport-agnostic 4+ player room lobby, live stage sync, rematch, heartbeat, and RollbackConfig handoff.
 */

#include <array>
#include <string_view>
#include <vector>

#include "wope/core/types.hpp"
#include "wope/net/rollback_session.hpp"
#include "wope/net/transport.hpp"

namespace wope::net {

enum class SessionState : u8 {
    Idle = 0,
    Hosting = 1,
    Joining = 2,
    Lobby = 3,
    InGame = 4,
    Disconnected = 5,
};

[[nodiscard]] constexpr const char* session_state_label(SessionState state) noexcept {
    switch (state) {
        case SessionState::Idle:
            return "IDLE";
        case SessionState::Hosting:
            return "HOSTING";
        case SessionState::Joining:
            return "JOINING...";
        case SessionState::Lobby:
            return "LOBBY";
        case SessionState::InGame:
            return "STARTING";
        case SessionState::Disconnected:
            return "DISCONNECTED";
    }
    return "IDLE";
}

enum class JoinRejectReason : u8 {
    None = 0,
    WrongCode = 1,
    RoomFull = 2,
    AlreadyStarted = 3,
};

struct SessionMember {
    PeerId peer_id{kInvalidPeerId};
    u32 player_slot{0U};
    bool occupied{false};
    bool ready{false};
    bool is_host{false};
    f32 time_since_heartbeat{0.0F};
};

struct SessionConfig {
    u32 max_players{kDefaultMaxPlayers};
    u32 input_delay{2U};
    u32 max_rollback_frames{12U};
    u32 checksum_interval{30U};
    f32 heartbeat_interval_s{0.5F};
    f32 disconnect_timeout_s{5.0F};
};

class SessionManager {
public:
    explicit SessionManager(INetworkTransport& transport, SessionConfig config = {});

    bool create_room(std::string_view room_code);
    bool join_room(PeerId host_peer, std::string_view room_code);
    void set_local_ready(bool ready);
    void set_lobby_stage(u32 stage_id, u32 mode_flags = 0U);
    bool start_match(u64 match_seed);
    bool return_to_lobby();
    bool accept_return_to_lobby(u32 stage_id, u32 mode_flags = 0U);
    void leave_room();

    void update(f32 dt);

    [[nodiscard]] RollbackConfig build_rollback_config() const noexcept;
    [[nodiscard]] SessionState state() const noexcept { return state_; }
    [[nodiscard]] const std::array<char, 4>& room_code() const noexcept { return room_code_; }
    [[nodiscard]] u32 local_slot() const noexcept { return local_slot_; }
    [[nodiscard]] PeerId host_peer() const noexcept { return host_peer_; }
    [[nodiscard]] u64 match_seed() const noexcept { return match_seed_; }
    [[nodiscard]] u32 stage_id() const noexcept { return stage_id_; }
    [[nodiscard]] u32 mode_flags() const noexcept { return mode_flags_; }
    [[nodiscard]] JoinRejectReason last_reject_reason() const noexcept { return reject_reason_; }
    [[nodiscard]] const std::array<SessionMember, kMaxSupportedPlayers>& members() const noexcept {
        return members_;
    }
    [[nodiscard]] u32 occupied_count() const noexcept;
    [[nodiscard]] bool all_ready() const noexcept;

private:
    void broadcast_lobby_state();
    void apply_roster(u32 max_players, const std::array<PeerId, kMaxSupportedPlayers>& peers,
                      u8 occupied_mask, u8 ready_mask);
    void reset_state(SessionState next_state);

    INetworkTransport& transport_;
    SessionConfig config_{};
    SessionState state_{SessionState::Idle};
    JoinRejectReason reject_reason_{JoinRejectReason::None};
    bool is_host_{false};
    std::array<char, 4> room_code_{'W', 'O', 'P', 'E'};
    PeerId host_peer_{kInvalidPeerId};
    u32 local_slot_{0U};
    u64 match_seed_{0ULL};
    u32 stage_id_{0U};
    u32 mode_flags_{0U};
    u32 active_player_count_{0U};
    std::array<SessionMember, kMaxSupportedPlayers> members_{};
    f32 heartbeat_timer_{0.0F};
    f32 join_retry_timer_{0.0F};
    bool local_ready_desired_{false};
    bool host_confirmed_ready_{false};
    f32 ready_retry_timer_{0.0F};
    f32 host_heartbeat_timer_{0.0F};
    u32 start_match_retries_left_{0U};
    f32 start_match_retry_timer_{0.0F};
    std::vector<u8> start_match_wire_{};
    u32 return_lobby_retries_left_{0U};
    f32 return_lobby_retry_timer_{0.0F};
    std::vector<u8> return_lobby_wire_{};
    std::vector<NetPacket> rx_scratch_{};
    std::vector<u8> tx_scratch_{};
};

}  // namespace wope::net
