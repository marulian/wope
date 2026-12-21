#include "wope/net/online_controller.hpp"

#include <algorithm>
#include <cstdio>
#include <utility>

#include "wope/core/log.hpp"

namespace wope::net {

OnlineController::OnlineController(WebTransport& transport, ISimulation& sim,
                                   SessionConfig session_config, OnlineCallbacks callbacks)
    : transport_(transport),
      sim_(sim),
      session_config_(session_config),
      callbacks_(std::move(callbacks)) {}

void OnlineController::set_callbacks(OnlineCallbacks callbacks) {
    callbacks_ = std::move(callbacks);
}

std::string OnlineController::sanitize_room_code(const std::array<char, 4>& code) {
    std::string out;
    out.reserve(4U);
    for (char c : code) {
        if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) {
            out.push_back(c);
        } else if (c >= 'a' && c <= 'z') {
            out.push_back(static_cast<char>(c - ('a' - 'A')));
        } else {
            out.push_back('?');
        }
    }
    return out;
}

bool OnlineController::host_room(std::string_view room_code, u32 initial_stage_id, u32 mode_flags) {
    rollback_.reset();
    match_started_ = false;
    notified_disconnect_mask_ = 0U;
    pace_skip_counter_ = 0U;
    session_ = std::make_unique<SessionManager>(transport_, session_config_);
    if (!session_->create_room(room_code)) {
        session_.reset();
        Log::write(LogLevel::Warn, "WopeNet",
                   std::string("FAILED TO CREATE ROOM: ") + std::string(room_code));
        return false;
    }
    session_->set_lobby_stage(initial_stage_id, mode_flags);
    last_stage_id_ = initial_stage_id;
    last_mode_flags_ = mode_flags;
    if (callbacks_.on_enter_lobby) {
        callbacks_.on_enter_lobby(initial_stage_id, mode_flags, false);
    }
    return true;
}

bool OnlineController::join_room(PeerId host_peer, std::string_view room_code) {
    rollback_.reset();
    match_started_ = false;
    notified_disconnect_mask_ = 0U;
    pace_skip_counter_ = 0U;
    session_ = std::make_unique<SessionManager>(transport_, session_config_);
    if (!session_->join_room(host_peer, room_code)) {
        session_.reset();
        Log::write(LogLevel::Warn, "WopeNet",
                   std::string("FAILED TO JOIN ROOM: ") + std::string(room_code));
        return false;
    }
    last_stage_id_ = 0U;
    last_mode_flags_ = 0U;
    if (callbacks_.on_enter_lobby) {
        callbacks_.on_enter_lobby(last_stage_id_, last_mode_flags_, false);
    }
    return true;
}

void OnlineController::set_local_ready(bool ready) {
    if (session_ != nullptr && session_->state() == SessionState::Lobby) {
        session_->set_local_ready(ready);
    }
}

void OnlineController::toggle_local_ready() {
    if (session_ == nullptr || session_->state() != SessionState::Lobby) {
        return;
    }
    const u32 slot = session_->local_slot();
    const bool cur_ready =
        slot < kMaxSupportedPlayers && session_->members()[slot].ready;
    session_->set_local_ready(!cur_ready);
}

void OnlineController::select_stage(u32 stage_id, u32 mode_flags) {
    if (session_ == nullptr || session_->state() != SessionState::Lobby || !is_host()) {
        return;
    }
    session_->set_lobby_stage(stage_id, mode_flags);
    last_stage_id_ = stage_id;
    last_mode_flags_ = mode_flags;
    if (callbacks_.on_stage_changed) {
        callbacks_.on_stage_changed(stage_id, mode_flags);
    }
}

bool OnlineController::start_match(u64 match_seed) {
    if (session_ == nullptr || session_->state() != SessionState::Lobby || !is_host() ||
        session_->occupied_count() < 1U) {
        return false;
    }
    const u64 seed = match_seed != 0ULL
                         ? match_seed
                         : (static_cast<u64>(seed_rng_.next_u32()) << 32U) |
                               static_cast<u64>(seed_rng_.next_u32() | 1U);
    return session_->start_match(seed);
}

void OnlineController::handle_return_to_lobby_local(u32 stage_id, u32 mode_flags) {
    rollback_.reset();
    match_started_ = false;
    notified_disconnect_mask_ = 0U;
    pace_skip_counter_ = 0U;
    last_stage_id_ = stage_id;
    last_mode_flags_ = mode_flags;
    if (callbacks_.on_enter_lobby) {
        callbacks_.on_enter_lobby(stage_id, mode_flags, true);
    }
}

bool OnlineController::return_to_lobby() {
    if (session_ == nullptr || session_->state() != SessionState::InGame || !is_host()) {
        return false;
    }
    if (!session_->return_to_lobby()) {
        return false;
    }
    handle_return_to_lobby_local(session_->stage_id(), session_->mode_flags());
    return true;
}

void OnlineController::leave_room() {
    if (session_ != nullptr) {
        session_->leave_room();
    }
    rollback_.reset();
    session_.reset();
    match_started_ = false;
    notified_disconnect_mask_ = 0U;
    pace_skip_counter_ = 0U;
    if (callbacks_.on_leave_room) {
        callbacks_.on_leave_room(false, JoinRejectReason::None);
    }
}

void OnlineController::shutdown() {
    rollback_.reset();
    session_.reset();
    match_started_ = false;
    notified_disconnect_mask_ = 0U;
}

bool OnlineController::is_active() const noexcept {
    return session_ != nullptr && session_->state() != SessionState::Idle;
}

bool OnlineController::is_in_lobby() const noexcept {
    return session_ != nullptr && session_->state() == SessionState::Lobby;
}

bool OnlineController::is_in_game() const noexcept {
    return session_ != nullptr && session_->state() == SessionState::InGame &&
           rollback_ != nullptr;
}

bool OnlineController::is_host() const noexcept {
    return session_ != nullptr && session_->host_peer() == transport_.local_peer_id();
}

u32 OnlineController::local_slot() const noexcept {
    return session_ != nullptr ? session_->local_slot() : 0U;
}

u32 OnlineController::stage_id() const noexcept {
    return session_ != nullptr ? session_->stage_id() : last_stage_id_;
}

u32 OnlineController::mode_flags() const noexcept {
    return session_ != nullptr ? session_->mode_flags() : last_mode_flags_;
}

u32 OnlineController::max_peer_rtt_ms() const noexcept {
    u32 max_rtt = 0U;
    if (session_ == nullptr) {
        return 0U;
    }
    const PeerId local_id = transport_.local_peer_id();
    for (const auto& m : session_->members()) {
        if (m.occupied && m.peer_id != local_id) {
            max_rtt = std::max(max_rtt, transport_.peer_rtt_ms(m.peer_id));
        }
    }
    return max_rtt;
}

void OnlineController::poll_ui_commands() {
    ui_cmds_.clear();
    transport_.poll_ui_commands(ui_cmds_);
    if (ui_cmds_.empty()) {
        return;
    }

    for (const auto& cmd : ui_cmds_) {
        switch (cmd.type) {
            case WebNetCommandType::HostRoom:
                if (cmd.local_peer != kInvalidPeerId) {
                    transport_.set_local_peer_id(cmd.local_peer);
                }
                (void)host_room(cmd.room_code, last_stage_id_, last_mode_flags_);
                break;
            case WebNetCommandType::JoinRoom:
                if (cmd.local_peer != kInvalidPeerId) {
                    transport_.set_local_peer_id(cmd.local_peer);
                }
                (void)join_room(cmd.host_peer, cmd.room_code);
                break;
            case WebNetCommandType::SetReady:
                set_local_ready(cmd.arg_bool);
                break;
            case WebNetCommandType::SelectStage:
                select_stage(cmd.arg_u32, last_mode_flags_);
                break;
            case WebNetCommandType::StartMatch:
                (void)start_match(0ULL);
                break;
            case WebNetCommandType::ReturnToLobby:
                (void)return_to_lobby();
                break;
            case WebNetCommandType::LeaveRoom:
                leave_room();
                break;
            case WebNetCommandType::None:
                break;
        }
    }
}

void OnlineController::update(f32 dt, u32 app_phase, u32 fallback_tick) {
    bool dirty = false;
    poll_ui_commands();
    if (!ui_cmds_.empty()) {
        dirty = true;
    }

    if (session_ != nullptr) {
        session_->update(dt);

        if (session_->state() == SessionState::Lobby) {
            const u32 st = session_->stage_id();
            const u32 mf = session_->mode_flags();
            if (st != last_stage_id_ || mf != last_mode_flags_) {
                last_stage_id_ = st;
                last_mode_flags_ = mf;
                dirty = true;
                if (callbacks_.on_stage_changed) {
                    callbacks_.on_stage_changed(st, mf);
                }
            }
        } else if (session_->state() == SessionState::InGame) {
            if (!match_started_) {
                match_started_ = true;
                notified_disconnect_mask_ = 0U;
                pace_skip_counter_ = 0U;
                const OnlineMatchInfo info{
                    .match_seed = session_->match_seed(),
                    .stage_id = session_->stage_id(),
                    .mode_flags = session_->mode_flags(),
                    .rollback_config = session_->build_rollback_config(),
                };
                if (callbacks_.on_start_match) {
                    callbacks_.on_start_match(info);
                }
                rollback_ =
                    std::make_unique<RollbackSession>(sim_, transport_, info.rollback_config);
                dirty = true;
            } else if (rollback_ != nullptr) {
                if (rollback_->return_to_lobby_received()) {
                    const u32 r_stage = rollback_->return_stage_id();
                    const u32 r_flags = rollback_->return_mode_flags();
                    if (session_->accept_return_to_lobby(r_stage, r_flags)) {
                        handle_return_to_lobby_local(r_stage, r_flags);
                        dirty = true;
                    }
                } else {
                    const u8 dc_mask = rollback_->stats().disconnected_mask;
                    const u8 newly_dc = static_cast<u8>(dc_mask & ~notified_disconnect_mask_);
                    if (newly_dc != 0U) {
                        notified_disconnect_mask_ |= newly_dc;
                        dirty = true;
                        for (u32 slot = 0U; slot < kMaxSupportedPlayers; ++slot) {
                            if ((newly_dc & static_cast<u8>(1U << slot)) != 0U &&
                                callbacks_.on_peer_disconnected) {
                                callbacks_.on_peer_disconnected(slot);
                            }
                        }
                    }
                }
            }
        } else if (session_->state() == SessionState::Disconnected) {
            const JoinRejectReason reason = session_->last_reject_reason();
            rollback_.reset();
            session_.reset();
            match_started_ = false;
            notified_disconnect_mask_ = 0U;
            pace_skip_counter_ = 0U;
            dirty = true;
            if (callbacks_.on_leave_room) {
                callbacks_.on_leave_room(true, reason);
            }
        }
    }

    status_publish_timer_ -= dt;
    if (dirty || status_publish_timer_ <= 0.0F) {
        status_publish_timer_ = 0.10F;
        publish_status(app_phase, fallback_tick);
    }
}

bool OnlineController::fixed_step(const PlayerInputFrame& local_input, f32 fixed_dt) {
    if (rollback_ == nullptr || session_ == nullptr ||
        session_->state() != SessionState::InGame) {
        return false;
    }
    if (rollback_->stats().frame_advantage >= 2 && (++pace_skip_counter_ % 3U) == 0U) {
        rollback_->poll_network(fixed_dt);
        return false;
    }
    return rollback_->advance_frame(local_input, fixed_dt);
}

std::string OnlineController::build_status_json(u32 app_phase, u32 fallback_tick) const {
    const unsigned sess_state =
        session_ != nullptr ? static_cast<unsigned>(session_->state()) : 0U;
    const bool host_flag = is_host();
    const std::string room_str =
        session_ != nullptr ? sanitize_room_code(session_->room_code()) : std::string{};
    const u32 st_id = stage_id();
    const u32 l_slot = local_slot();
    const u32 occupied = session_ != nullptr ? session_->occupied_count() : 0U;
    const bool ready_all = session_ != nullptr && session_->all_ready();
    const u32 rtt = max_peer_rtt_ms();
    const u8 dc_mask = rollback_ != nullptr ? rollback_->stats().disconnected_mask : 0U;

    std::string members_json = "[";
    if (session_ != nullptr) {
        const auto& members = session_->members();
        for (u32 i = 0U; i < kMaxSupportedPlayers; ++i) {
            if (i > 0U) {
                members_json.push_back(',');
            }
            const auto& m = members[i];
            char mbuf[128]{};
            std::snprintf(mbuf, sizeof(mbuf),
                          "{\"slot\":%u,\"peerId\":%u,\"occupied\":%s,\"ready\":%s,\"isHost\":%s}",
                          i, m.peer_id, m.occupied ? "true" : "false", m.ready ? "true" : "false",
                          m.is_host ? "true" : "false");
            members_json += mbuf;
        }
    }
    members_json.push_back(']');

    const u32 current_tick =
        rollback_ != nullptr ? rollback_->stats().current_tick : fallback_tick;
    const u32 rollback_count =
        rollback_ != nullptr ? rollback_->stats().rollback_count : 0U;
    const u32 desync_count = rollback_ != nullptr ? rollback_->stats().desync_count : 0U;
    const u32 stall_frames = rollback_ != nullptr ? rollback_->stats().stall_frames : 0U;

    std::string json;
    json.reserve(576U);
    char head[352]{};
    std::snprintf(
        head, sizeof(head),
        "{\"phase\":%u,\"sessionState\":%u,\"isHost\":%s,\"roomCode\":\"%s\","
        "\"stageId\":%u,\"circuitId\":%u,\"localSlot\":%u,\"occupiedCount\":%u,\"allReady\":%s,",
        app_phase, sess_state, host_flag ? "true" : "false", room_str.c_str(), st_id, st_id, l_slot,
        occupied, ready_all ? "true" : "false");
    json += head;
    json += "\"members\":";
    json += members_json;

    char tail[192]{};
    std::snprintf(
        tail, sizeof(tail),
        ",\"rttMs\":%u,\"currentTick\":%u,\"rollbackCount\":%u,"
        "\"desyncCount\":%u,\"stallFrames\":%u,\"disconnectedMask\":%u}",
        rtt, current_tick, rollback_count, desync_count, stall_frames,
        static_cast<unsigned>(dc_mask));
    json += tail;
    return json;
}

void OnlineController::publish_status(u32 app_phase, u32 fallback_tick) {
    transport_.publish_status_json(build_status_json(app_phase, fallback_tick));
}

}  // namespace wope::net
