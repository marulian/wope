#include "wope/net/session_manager.hpp"

#include <algorithm>
#include <cctype>

#include "wope/net/protocol.hpp"

namespace wope::net {

namespace {

[[nodiscard]] std::array<char, 4> normalize_room_code(std::string_view code) noexcept {
    std::array<char, 4> out{'A', 'A', 'A', 'A'};
    for (usize i = 0U; i < 4U && i < code.size(); ++i) {
        out[i] = static_cast<char>(std::toupper(static_cast<unsigned char>(code[i])));
    }
    return out;
}

[[nodiscard]] SessionConfig sanitize_session_config(SessionConfig cfg) noexcept {
    cfg.max_players = std::clamp(cfg.max_players, 1U, kMaxSupportedPlayers);
    cfg.input_delay = std::min(cfg.input_delay, 6U);
    cfg.max_rollback_frames = std::clamp(cfg.max_rollback_frames, 1U, 32U);
    return cfg;
}

}  // namespace

SessionManager::SessionManager(INetworkTransport& transport, SessionConfig config)
    : transport_(transport), config_(sanitize_session_config(config)) {
    reset_state(SessionState::Idle);
}

void SessionManager::reset_state(SessionState next_state) {
    state_ = next_state;
    is_host_ = false;
    host_peer_ = kInvalidPeerId;
    local_slot_ = 0U;
    match_seed_ = 0ULL;
    stage_id_ = 0U;
    mode_flags_ = 0U;
    active_player_count_ = 0U;
    heartbeat_timer_ = 0.0F;
    join_retry_timer_ = 0.0F;
    local_ready_desired_ = false;
    host_confirmed_ready_ = false;
    ready_retry_timer_ = 0.0F;
    host_heartbeat_timer_ = 0.0F;
    start_match_retries_left_ = 0U;
    start_match_retry_timer_ = 0.0F;
    start_match_wire_.clear();
    return_lobby_retries_left_ = 0U;
    return_lobby_retry_timer_ = 0.0F;
    return_lobby_wire_.clear();
    for (u32 i = 0U; i < kMaxSupportedPlayers; ++i) {
        members_[i] = SessionMember{.peer_id = kInvalidPeerId, .player_slot = i};
    }
}

bool SessionManager::create_room(std::string_view room_code) {
    reset_state(SessionState::Lobby);
    reject_reason_ = JoinRejectReason::None;
    room_code_ = normalize_room_code(room_code);
    is_host_ = true;
    host_peer_ = transport_.local_peer_id();
    local_slot_ = 0U;
    members_[0] = SessionMember{
        .peer_id = host_peer_,
        .player_slot = 0U,
        .occupied = true,
        .ready = false,
        .is_host = true,
        .time_since_heartbeat = 0.0F,
    };
    return true;
}

bool SessionManager::join_room(PeerId host_peer, std::string_view room_code) {
    if (host_peer == kInvalidPeerId) {
        return false;
    }
    reset_state(SessionState::Joining);
    reject_reason_ = JoinRejectReason::None;
    room_code_ = normalize_room_code(room_code);
    is_host_ = false;
    host_peer_ = host_peer;

    JoinRequestPacket req{.room_code = room_code_, .client_peer = transport_.local_peer_id()};
    encode_join_request(req, tx_scratch_);
    (void)transport_.send_unreliable(host_peer_, tx_scratch_);
    join_retry_timer_ = 0.25F;
    return true;
}

void SessionManager::set_local_ready(bool ready) {
    if (state_ != SessionState::Lobby || local_slot_ >= kMaxSupportedPlayers) {
        return;
    }
    local_ready_desired_ = ready;
    if (is_host_) {
        members_[local_slot_].ready = ready;
        host_confirmed_ready_ = ready;
        broadcast_lobby_state();
    } else if (host_peer_ != kInvalidPeerId) {
        members_[local_slot_].ready = ready;
        ReadyTogglePacket pkt{.player_slot = local_slot_, .ready = ready};
        encode_ready_toggle(pkt, tx_scratch_);
        (void)transport_.send_unreliable(host_peer_, tx_scratch_);
        ready_retry_timer_ = 0.15F;
    }
}

void SessionManager::set_lobby_stage(u32 stage_id, u32 mode_flags) {
    if (!is_host_ || state_ != SessionState::Lobby) {
        return;
    }
    stage_id_ = stage_id;
    mode_flags_ = mode_flags;
    broadcast_lobby_state();
}

bool SessionManager::start_match(u64 match_seed) {
    if (!is_host_ || state_ != SessionState::Lobby) {
        return false;
    }

    std::array<SessionMember, kMaxSupportedPlayers> compacted{};
    for (u32 i = 0U; i < kMaxSupportedPlayers; ++i) {
        compacted[i] = SessionMember{.peer_id = kInvalidPeerId, .player_slot = i};
    }

    std::array<PeerId, kMaxSupportedPlayers> peers{};
    peers.fill(kInvalidPeerId);
    u32 count = 0U;
    for (u32 i = 0U; i < config_.max_players; ++i) {
        if (members_[i].occupied && members_[i].peer_id != kInvalidPeerId) {
            compacted[count] = members_[i];
            compacted[count].player_slot = count;
            peers[count] = compacted[count].peer_id;
            ++count;
        }
    }
    if (count == 0U) {
        return false;
    }

    members_ = compacted;
    const PeerId local_id = transport_.local_peer_id();
    for (u32 i = 0U; i < count; ++i) {
        if (members_[i].peer_id == local_id) {
            local_slot_ = i;
            break;
        }
    }

    match_seed_ = match_seed;
    active_player_count_ = count;
    return_lobby_retries_left_ = 0U;
    return_lobby_wire_.clear();
    state_ = SessionState::InGame;

    StartMatchPacket pkt{};
    pkt.match_seed = match_seed_;
    pkt.player_count = active_player_count_;
    pkt.input_delay = config_.input_delay;
    pkt.max_rollback_frames = config_.max_rollback_frames;
    pkt.player_peers = peers;
    pkt.stage_id = stage_id_;
    pkt.mode_flags = mode_flags_;
    encode_start_match(pkt, start_match_wire_);

    for (u32 i = 0U; i < active_player_count_; ++i) {
        if (members_[i].occupied && members_[i].peer_id != local_id) {
            (void)transport_.send_unreliable(members_[i].peer_id, start_match_wire_);
        }
    }
    start_match_retries_left_ = 6U;
    start_match_retry_timer_ = 0.05F;
    return true;
}

bool SessionManager::return_to_lobby() {
    if (!is_host_ || state_ != SessionState::InGame) {
        return false;
    }

    start_match_retries_left_ = 0U;
    start_match_wire_.clear();
    active_player_count_ = 0U;
    local_ready_desired_ = false;
    host_confirmed_ready_ = false;
    heartbeat_timer_ = 0.0F;
    for (u32 i = 0U; i < kMaxSupportedPlayers; ++i) {
        members_[i].ready = false;
        members_[i].time_since_heartbeat = 0.0F;
    }
    state_ = SessionState::Lobby;

    ReturnToLobbyPacket pkt{.stage_id = stage_id_, .mode_flags = mode_flags_};
    encode_return_to_lobby(pkt, return_lobby_wire_);
    const PeerId local_id = transport_.local_peer_id();
    for (u32 i = 0U; i < config_.max_players; ++i) {
        if (members_[i].occupied && members_[i].peer_id != local_id) {
            (void)transport_.send_unreliable(members_[i].peer_id, return_lobby_wire_);
        }
    }
    return_lobby_retries_left_ = 6U;
    return_lobby_retry_timer_ = 0.05F;
    broadcast_lobby_state();
    return true;
}

bool SessionManager::accept_return_to_lobby(u32 stage_id, u32 mode_flags) {
    if (is_host_ || state_ != SessionState::InGame) {
        return false;
    }
    stage_id_ = stage_id;
    mode_flags_ = mode_flags;
    active_player_count_ = 0U;
    local_ready_desired_ = false;
    host_confirmed_ready_ = false;
    host_heartbeat_timer_ = 0.0F;
    heartbeat_timer_ = 0.0F;
    for (u32 i = 0U; i < kMaxSupportedPlayers; ++i) {
        members_[i].ready = false;
        members_[i].time_since_heartbeat = 0.0F;
    }
    state_ = SessionState::Lobby;
    return true;
}

void SessionManager::leave_room() {
    if (state_ == SessionState::Lobby || state_ == SessionState::InGame) {
        LeaveRoomPacket pkt{.player_slot = local_slot_};
        encode_leave_room(pkt, tx_scratch_);
        const PeerId local_id = transport_.local_peer_id();
        if (is_host_) {
            for (u32 i = 0U; i < config_.max_players; ++i) {
                if (members_[i].occupied && members_[i].peer_id != local_id) {
                    (void)transport_.send_unreliable(members_[i].peer_id, tx_scratch_);
                }
            }
        } else if (host_peer_ != kInvalidPeerId) {
            (void)transport_.send_unreliable(host_peer_, tx_scratch_);
        }
    }
    reset_state(SessionState::Idle);
}

void SessionManager::apply_roster(u32 max_players,
                                  const std::array<PeerId, kMaxSupportedPlayers>& peers,
                                  u8 occupied_mask, u8 ready_mask) {
    config_.max_players = std::clamp(max_players, 1U, kMaxSupportedPlayers);
    for (u32 i = 0U; i < kMaxSupportedPlayers; ++i) {
        const bool occ = (occupied_mask & static_cast<u8>(1U << i)) != 0U;
        const bool rdy = (ready_mask & static_cast<u8>(1U << i)) != 0U;
        members_[i].player_slot = i;
        members_[i].occupied = occ;
        members_[i].ready = rdy;
        members_[i].peer_id = occ ? peers[i] : kInvalidPeerId;
        members_[i].is_host = occ && (peers[i] == host_peer_);
    }
}

void SessionManager::broadcast_lobby_state() {
    if (!is_host_) {
        return;
    }
    LobbyStatePacket pkt{};
    pkt.room_code = room_code_;
    pkt.max_players = config_.max_players;
    pkt.stage_id = stage_id_;
    pkt.mode_flags = mode_flags_;
    for (u32 i = 0U; i < config_.max_players; ++i) {
        if (members_[i].occupied) {
            pkt.occupied_mask |= static_cast<u8>(1U << i);
            pkt.roster_peers[i] = members_[i].peer_id;
            if (members_[i].ready) {
                pkt.ready_mask |= static_cast<u8>(1U << i);
            }
        } else {
            pkt.roster_peers[i] = kInvalidPeerId;
        }
    }
    encode_lobby_state(pkt, tx_scratch_);

    const PeerId local_id = transport_.local_peer_id();
    for (u32 i = 0U; i < config_.max_players; ++i) {
        if (members_[i].occupied && members_[i].peer_id != local_id) {
            (void)transport_.send_unreliable(members_[i].peer_id, tx_scratch_);
        }
    }
}

void SessionManager::update(f32 dt) {
    if (state_ == SessionState::Idle || state_ == SessionState::Disconnected) {
        return;
    }

    if (state_ == SessionState::InGame) {
        if (is_host_ && start_match_retries_left_ > 0U) {
            start_match_retry_timer_ -= dt;
            if (start_match_retry_timer_ <= 0.0F) {
                const PeerId local_id = transport_.local_peer_id();
                for (u32 i = 0U; i < active_player_count_; ++i) {
                    if (members_[i].occupied && members_[i].peer_id != local_id) {
                        (void)transport_.send_unreliable(members_[i].peer_id, start_match_wire_);
                    }
                }
                --start_match_retries_left_;
                start_match_retry_timer_ = 0.05F;
            }
        }
        return;
    }

    if (is_host_ && state_ == SessionState::Lobby && return_lobby_retries_left_ > 0U) {
        return_lobby_retry_timer_ -= dt;
        if (return_lobby_retry_timer_ <= 0.0F) {
            const PeerId local_id = transport_.local_peer_id();
            for (u32 i = 0U; i < config_.max_players; ++i) {
                if (members_[i].occupied && members_[i].peer_id != local_id) {
                    (void)transport_.send_unreliable(members_[i].peer_id, return_lobby_wire_);
                }
            }
            --return_lobby_retries_left_;
            return_lobby_retry_timer_ = 0.05F;
        }
    }

    if (state_ == SessionState::Joining && !is_host_) {
        join_retry_timer_ -= dt;
        if (join_retry_timer_ <= 0.0F) {
            join_retry_timer_ = 0.25F;
            JoinRequestPacket req{.room_code = room_code_,
                                  .client_peer = transport_.local_peer_id()};
            encode_join_request(req, tx_scratch_);
            (void)transport_.send_unreliable(host_peer_, tx_scratch_);
        }
    }

    rx_scratch_.clear();
    transport_.poll_packets(rx_scratch_);

    bool roster_changed = false;
    for (const auto& net_pkt : rx_scratch_) {
        const PacketType type = peek_packet_type(net_pkt.payload);
        if (is_host_) {
            if (type == PacketType::JoinRequest) {
                JoinRequestPacket req{};
                if (!decode_join_request(net_pkt.payload, req)) {
                    continue;
                }
                const PeerId sender = net_pkt.from_peer;
                if (sender == kInvalidPeerId) {
                    continue;
                }
                if (req.room_code != room_code_) {
                    JoinRejectPacket rej{.reason = static_cast<u8>(JoinRejectReason::WrongCode)};
                    encode_join_reject(rej, tx_scratch_);
                    (void)transport_.send_unreliable(sender, tx_scratch_);
                    continue;
                }
                if (state_ != SessionState::Lobby) {
                    JoinRejectPacket rej{
                        .reason = static_cast<u8>(JoinRejectReason::AlreadyStarted)};
                    encode_join_reject(rej, tx_scratch_);
                    (void)transport_.send_unreliable(sender, tx_scratch_);
                    continue;
                }
                u32 slot = kMaxSupportedPlayers;
                for (u32 i = 0U; i < config_.max_players; ++i) {
                    if (members_[i].occupied && members_[i].peer_id == sender) {
                        slot = i;
                        members_[i].time_since_heartbeat = 0.0F;
                        break;
                    }
                }
                if (slot >= config_.max_players) {
                    for (u32 i = 0U; i < config_.max_players; ++i) {
                        if (!members_[i].occupied) {
                            slot = i;
                            members_[i] = SessionMember{
                                .peer_id = sender,
                                .player_slot = i,
                                .occupied = true,
                                .ready = false,
                                .is_host = false,
                                .time_since_heartbeat = 0.0F,
                            };
                            roster_changed = true;
                            break;
                        }
                    }
                }
                if (slot >= config_.max_players) {
                    JoinRejectPacket rej{.reason = static_cast<u8>(JoinRejectReason::RoomFull)};
                    encode_join_reject(rej, tx_scratch_);
                    (void)transport_.send_unreliable(sender, tx_scratch_);
                    continue;
                }

                JoinAcceptPacket acc{};
                acc.room_code = room_code_;
                acc.assigned_slot = slot;
                acc.max_players = config_.max_players;
                acc.host_peer = host_peer_;
                acc.stage_id = stage_id_;
                acc.mode_flags = mode_flags_;
                for (u32 i = 0U; i < config_.max_players; ++i) {
                    if (members_[i].occupied) {
                        acc.occupied_mask |= static_cast<u8>(1U << i);
                        acc.roster_peers[i] = members_[i].peer_id;
                        if (members_[i].ready) {
                            acc.ready_mask |= static_cast<u8>(1U << i);
                        }
                    } else {
                        acc.roster_peers[i] = kInvalidPeerId;
                    }
                }
                encode_join_accept(acc, tx_scratch_);
                (void)transport_.send_unreliable(sender, tx_scratch_);
            } else if (type == PacketType::ReadyToggle) {
                ReadyTogglePacket rt{};
                if (decode_ready_toggle(net_pkt.payload, rt) &&
                    rt.player_slot < config_.max_players &&
                    members_[rt.player_slot].occupied &&
                    members_[rt.player_slot].peer_id == net_pkt.from_peer) {
                    members_[rt.player_slot].ready = rt.ready;
                    members_[rt.player_slot].time_since_heartbeat = 0.0F;
                    roster_changed = true;
                }
            } else if (type == PacketType::Heartbeat) {
                HeartbeatPacket hb{};
                if (decode_heartbeat(net_pkt.payload, hb)) {
                    for (u32 i = 0U; i < config_.max_players; ++i) {
                        if (members_[i].occupied && members_[i].peer_id == net_pkt.from_peer) {
                            members_[i].time_since_heartbeat = 0.0F;
                        }
                    }
                }
            } else if (type == PacketType::LeaveRoom) {
                LeaveRoomPacket lv{};
                if (decode_leave_room(net_pkt.payload, lv) &&
                    lv.player_slot < config_.max_players &&
                    members_[lv.player_slot].occupied &&
                    members_[lv.player_slot].peer_id == net_pkt.from_peer) {
                    members_[lv.player_slot] = SessionMember{.player_slot = lv.player_slot};
                    roster_changed = true;
                }
            }
        } else {
            if (type == PacketType::JoinAccept && state_ == SessionState::Joining) {
                JoinAcceptPacket acc{};
                if (net_pkt.from_peer == host_peer_ &&
                    decode_join_accept(net_pkt.payload, acc) && acc.room_code == room_code_ &&
                    acc.assigned_slot < acc.max_players) {
                    local_slot_ = acc.assigned_slot;
                    host_peer_ = acc.host_peer;
                    stage_id_ = acc.stage_id;
                    mode_flags_ = acc.mode_flags;
                    host_heartbeat_timer_ = 0.0F;
                    apply_roster(acc.max_players, acc.roster_peers, acc.occupied_mask,
                                 acc.ready_mask);
                    host_confirmed_ready_ = members_[local_slot_].ready;
                    local_ready_desired_ = host_confirmed_ready_;
                    state_ = SessionState::Lobby;
                }
            } else if (type == PacketType::JoinReject && state_ == SessionState::Joining) {
                JoinRejectPacket rej{};
                if (net_pkt.from_peer == host_peer_ &&
                    decode_join_reject(net_pkt.payload, rej)) {
                    reject_reason_ = static_cast<JoinRejectReason>(rej.reason);
                    state_ = SessionState::Disconnected;
                }
            } else if (type == PacketType::LobbyState &&
                       (state_ == SessionState::Lobby || state_ == SessionState::Joining)) {
                LobbyStatePacket ls{};
                if (net_pkt.from_peer == host_peer_ &&
                    decode_lobby_state(net_pkt.payload, ls) && ls.room_code == room_code_) {
                    const PeerId local_id = transport_.local_peer_id();
                    u32 found_slot = kMaxSupportedPlayers;
                    for (u32 i = 0U; i < ls.max_players; ++i) {
                        const bool occ = (ls.occupied_mask & static_cast<u8>(1U << i)) != 0U;
                        if (occ && ls.roster_peers[i] == local_id) {
                            found_slot = i;
                            break;
                        }
                    }
                    if (found_slot >= ls.max_players) {
                        if (state_ == SessionState::Lobby) {
                            state_ = SessionState::Disconnected;
                        }
                        continue;
                    }
                    local_slot_ = found_slot;
                    stage_id_ = ls.stage_id;
                    mode_flags_ = ls.mode_flags;
                    host_heartbeat_timer_ = 0.0F;
                    apply_roster(ls.max_players, ls.roster_peers, ls.occupied_mask, ls.ready_mask);
                    host_confirmed_ready_ = members_[local_slot_].ready;
                    if (state_ == SessionState::Joining) {
                        local_ready_desired_ = host_confirmed_ready_;
                        state_ = SessionState::Lobby;
                    }
                }
            } else if (type == PacketType::StartMatch &&
                       (state_ == SessionState::Lobby || state_ == SessionState::InGame)) {
                StartMatchPacket sm{};
                if (net_pkt.from_peer == host_peer_ && decode_start_match(net_pkt.payload, sm)) {
                    const PeerId local_id = transport_.local_peer_id();
                    u32 found_slot = kMaxSupportedPlayers;
                    for (u32 i = 0U; i < sm.player_count; ++i) {
                        if (sm.player_peers[i] == local_id) {
                            found_slot = i;
                            break;
                        }
                    }
                    if (found_slot >= sm.player_count) {
                        state_ = SessionState::Disconnected;
                        continue;
                    }
                    local_slot_ = found_slot;
                    match_seed_ = sm.match_seed;
                    stage_id_ = sm.stage_id;
                    mode_flags_ = sm.mode_flags;
                    active_player_count_ = sm.player_count;
                    config_.input_delay = std::min(sm.input_delay, 6U);
                    config_.max_rollback_frames = std::clamp(sm.max_rollback_frames, 1U, 32U);
                    host_heartbeat_timer_ = 0.0F;
                    for (u32 i = 0U; i < kMaxSupportedPlayers; ++i) {
                        const bool occ = (i < active_player_count_) &&
                                         (sm.player_peers[i] != kInvalidPeerId);
                        members_[i].player_slot = i;
                        members_[i].peer_id = occ ? sm.player_peers[i] : kInvalidPeerId;
                        members_[i].occupied = occ;
                        members_[i].is_host = occ && (sm.player_peers[i] == host_peer_);
                    }
                    state_ = SessionState::InGame;
                }
            } else if (type == PacketType::Heartbeat) {
                HeartbeatPacket hb{};
                if (net_pkt.from_peer == host_peer_ && decode_heartbeat(net_pkt.payload, hb)) {
                    host_heartbeat_timer_ = 0.0F;
                    if (local_slot_ < kMaxSupportedPlayers) {
                        members_[local_slot_].time_since_heartbeat = 0.0F;
                    }
                }
            } else if (type == PacketType::LeaveRoom) {
                LeaveRoomPacket lv{};
                if (decode_leave_room(net_pkt.payload, lv) && net_pkt.from_peer == host_peer_) {
                    state_ = SessionState::Disconnected;
                }
            }
        }
    }

    if (is_host_ && state_ == SessionState::Lobby) {
        const PeerId local_id = transport_.local_peer_id();
        for (u32 i = 0U; i < config_.max_players; ++i) {
            if (members_[i].occupied && members_[i].peer_id != local_id) {
                members_[i].time_since_heartbeat += dt;
                if (members_[i].time_since_heartbeat >= config_.disconnect_timeout_s) {
                    members_[i] = SessionMember{.player_slot = i};
                    roster_changed = true;
                }
            }
        }
        if (roster_changed) {
            broadcast_lobby_state();
        }
    }

    if (!is_host_ && state_ == SessionState::Lobby && host_confirmed_ready_ != local_ready_desired_ &&
        host_peer_ != kInvalidPeerId) {
        ready_retry_timer_ -= dt;
        if (ready_retry_timer_ <= 0.0F) {
            ready_retry_timer_ = 0.15F;
            ReadyTogglePacket pkt{.player_slot = local_slot_, .ready = local_ready_desired_};
            encode_ready_toggle(pkt, tx_scratch_);
            (void)transport_.send_unreliable(host_peer_, tx_scratch_);
        }
    }

    if (!is_host_ && (state_ == SessionState::Lobby || state_ == SessionState::Joining)) {
        host_heartbeat_timer_ += dt;
        if (host_heartbeat_timer_ >= config_.disconnect_timeout_s) {
            state_ = SessionState::Disconnected;
            return;
        }
    }

    if (state_ == SessionState::Lobby) {
        heartbeat_timer_ += dt;
        if (heartbeat_timer_ >= config_.heartbeat_interval_s) {
            heartbeat_timer_ = 0.0F;
            HeartbeatPacket hb{.sender_peer = transport_.local_peer_id()};
            encode_heartbeat(hb, tx_scratch_);
            if (is_host_) {
                const PeerId local_id = transport_.local_peer_id();
                for (u32 i = 0U; i < config_.max_players; ++i) {
                    if (members_[i].occupied && members_[i].peer_id != local_id) {
                        (void)transport_.send_unreliable(members_[i].peer_id, tx_scratch_);
                    }
                }
            } else if (host_peer_ != kInvalidPeerId) {
                (void)transport_.send_unreliable(host_peer_, tx_scratch_);
            }
        }
    }
}

u32 SessionManager::occupied_count() const noexcept {
    u32 count = 0U;
    for (u32 i = 0U; i < config_.max_players; ++i) {
        if (members_[i].occupied) {
            ++count;
        }
    }
    return count;
}

bool SessionManager::all_ready() const noexcept {
    u32 count = 0U;
    for (u32 i = 0U; i < config_.max_players; ++i) {
        if (members_[i].occupied) {
            ++count;
            if (!members_[i].ready) {
                return false;
            }
        }
    }
    return count > 0U;
}

RollbackConfig SessionManager::build_rollback_config() const noexcept {
    RollbackConfig cfg{};
    cfg.player_count = active_player_count_ > 0U ? active_player_count_ : occupied_count();
    cfg.local_player_index = local_slot_;
    cfg.input_delay = config_.input_delay;
    cfg.max_rollback_frames = config_.max_rollback_frames;
    cfg.checksum_interval = config_.checksum_interval;
    cfg.host_peer = host_peer_;
    cfg.disconnect_timeout_s = config_.disconnect_timeout_s;
    cfg.player_peers.fill(kInvalidPeerId);
    for (u32 i = 0U; i < kMaxSupportedPlayers; ++i) {
        if (members_[i].occupied) {
            cfg.player_peers[i] = members_[i].peer_id;
        }
    }
    return cfg;
}

}  // namespace wope::net
