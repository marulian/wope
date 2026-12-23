#include "wope/net/rollback_session.hpp"

#include <algorithm>

namespace wope::net {

namespace {

[[nodiscard]] RollbackConfig sanitize_config(RollbackConfig cfg) noexcept {
    cfg.player_count = std::clamp(cfg.player_count, 1U, kMaxSupportedPlayers);
    if (cfg.local_player_index >= cfg.player_count) {
        cfg.local_player_index = 0U;
    }
    cfg.input_delay = std::min(cfg.input_delay, 6U);
    cfg.max_rollback_frames = std::clamp(cfg.max_rollback_frames, 1U, 32U);
    return cfg;
}

}  // namespace

RollbackSession::RollbackSession(ISimulation& sim, INetworkTransport& transport,
                                 RollbackConfig config)
    : sim_(sim),
      transport_(transport),
      config_(sanitize_config(config)),
      snapshots_(static_cast<usize>(config_.max_rollback_frames) * 3U + 16U) {
    disconnect_tick_.fill(kNoDisconnectTick);
    for (u32 p = 0U; p < config_.player_count; ++p) {
        for (u32 t = 0U; t < config_.input_delay; ++t) {
            auto& slot = input_history_[p][t % kInputRingSize];
            slot.tick = t;
            slot.confirmed = true;
            slot.predicted = false;
            slot.confirmed_frame = PlayerInputFrame{};
            has_confirmed_any_[p] = true;
            newest_confirmed_tick_[p] = t;
            newest_confirmed_frame_[p] = PlayerInputFrame{};
        }
    }
}

bool RollbackSession::is_peer_connected(u32 player_index) const noexcept {
    if (player_index >= config_.player_count) {
        return false;
    }
    return !peer_disconnected_[player_index];
}

u32 RollbackSession::first_unconfirmed_tick(u32 player_index) const noexcept {
    if (player_index >= config_.player_count || !has_confirmed_any_[player_index]) {
        return 0U;
    }
    const u32 start = stats_.confirmed_tick;
    const u32 end = newest_confirmed_tick_[player_index];
    if (end < start) {
        return start;
    }
    for (u32 t = start; t <= end; ++t) {
        const auto& slot = input_history_[player_index][t % kInputRingSize];
        if (!slot.confirmed || slot.tick != t) {
            return t;
        }
    }
    return end + 1U;
}

u32 RollbackSession::oldest_rollback_tick() const noexcept {
    if (stats_.current_tick == 0U) {
        return 0U;
    }
    const u32 cap = static_cast<u32>(snapshots_.capacity());
    const u32 start = stats_.current_tick > cap ? (stats_.current_tick - cap) : 0U;
    for (u32 t = start; t < stats_.current_tick; ++t) {
        if (snapshots_.has_tick(t)) {
            return t;
        }
    }
    return stats_.current_tick;
}

u8 RollbackSession::disconnected_mask_for_tick(u32 tick) const noexcept {
    u8 mask = 0U;
    for (u32 p = 0U; p < config_.player_count; ++p) {
        if (peer_disconnected_[p] && tick >= disconnect_tick_[p]) {
            mask |= static_cast<u8>(1U << p);
        }
    }
    return mask;
}

bool RollbackSession::all_disconnects_converged() const noexcept {
    u8 connected_mask = 0U;
    for (u32 p = 0U; p < config_.player_count; ++p) {
        if (!peer_disconnected_[p]) {
            connected_mask |= static_cast<u8>(1U << p);
        }
    }
    for (u32 p = 0U; p < config_.player_count; ++p) {
        if (peer_disconnected_[p] &&
            (peer_disconnect_acks_[p] & connected_mask) != connected_mask) {
            return false;
        }
    }
    return true;
}

void RollbackSession::send_peer_disconnect(u32 player_index, PeerId target_peer) {
    const PeerId local_peer = transport_.local_peer_id();
    if (player_index >= config_.player_count || !peer_disconnected_[player_index] ||
        target_peer == kInvalidPeerId || target_peer == local_peer) {
        return;
    }
    const PeerDisconnectPacket pd{
        .player_slot = player_index,
        .disconnect_tick = disconnect_tick_[player_index],
        .ack_mask = peer_disconnect_acks_[player_index],
    };
    encode_peer_disconnect(pd, tx_scratch_);
    (void)transport_.send_unreliable(target_peer, tx_scratch_);
}

void RollbackSession::broadcast_unconverged_disconnects() {
    for (u32 p = 0U; p < config_.player_count; ++p) {
        if (!peer_disconnected_[p]) {
            continue;
        }
        for (u32 r = 0U; r < config_.player_count; ++r) {
            if (r == config_.local_player_index || peer_disconnected_[r]) {
                continue;
            }
            if ((peer_disconnect_acks_[p] & static_cast<u8>(1U << r)) == 0U) {
                send_peer_disconnect(p, config_.player_peers[r]);
            }
        }
    }
}

void RollbackSession::apply_peer_disconnect(u32 player_index, u32 proposed_tick,
                                            u8 reporter_ack_mask, PeerId reporter_peer,
                                            u32& earliest_mispredicted) {
    if (player_index >= config_.player_count || player_index == config_.local_player_index) {
        return;
    }

    const u32 local_cutover = peer_disconnected_[player_index]
                                  ? disconnect_tick_[player_index]
                                  : first_unconfirmed_tick(player_index);
    u32 consensus_tick = std::min(local_cutover, proposed_tick);
    if (consensus_tick < stats_.current_tick && !snapshots_.has_tick(consensus_tick)) {
        consensus_tick = std::max(consensus_tick, oldest_rollback_tick());
    }

    u32 reporter_slot = config_.player_count;
    if (reporter_peer != kInvalidPeerId) {
        for (u32 r = 0U; r < config_.player_count; ++r) {
            if (r != config_.local_player_index && r != player_index &&
                config_.player_peers[r] == reporter_peer) {
                reporter_slot = r;
                break;
            }
        }
    }

    if (!peer_disconnected_[player_index] || consensus_tick < disconnect_tick_[player_index]) {
        peer_disconnected_[player_index] = true;
        disconnect_tick_[player_index] = consensus_tick;
        stats_.disconnected_mask |= static_cast<u8>(1U << player_index);
        if (config_.host_peer != kInvalidPeerId &&
            config_.player_peers[player_index] == config_.host_peer) {
            host_disconnected_ = true;
        }

        peer_disconnect_acks_[player_index] =
            static_cast<u8>(1U << config_.local_player_index);
        if (reporter_slot < config_.player_count && proposed_tick == consensus_tick) {
            peer_disconnect_acks_[player_index] |= static_cast<u8>(1U << reporter_slot);
        }

        const u32 raw_end = std::max(
            std::max(stats_.current_tick + config_.input_delay, newest_confirmed_tick_[player_index]),
            consensus_tick);
        const u32 fill_end =
            std::min(raw_end, consensus_tick + static_cast<u32>(kInputRingSize) - 1U);
        for (u32 t = consensus_tick; t <= fill_end; ++t) {
            auto& slot = input_history_[player_index][t % kInputRingSize];
            slot.tick = t;
            slot.confirmed = true;
            slot.predicted = false;
            slot.confirmed_frame = PlayerInputFrame{};
        }
        has_confirmed_any_[player_index] = true;
        newest_confirmed_tick_[player_index] = fill_end;
        newest_confirmed_frame_[player_index] = PlayerInputFrame{};

        if (consensus_tick < stats_.confirmed_tick) {
            stats_.confirmed_tick = consensus_tick;
        }
        for (auto it = local_checksums_.begin(); it != local_checksums_.end();) {
            if (it->first >= consensus_tick) {
                it = local_checksums_.erase(it);
            } else {
                ++it;
            }
        }
        for (auto it = remote_checksums_.begin(); it != remote_checksums_.end();) {
            if (it->first >= consensus_tick) {
                it = remote_checksums_.erase(it);
            } else {
                ++it;
            }
        }

        // Always rewind to consensus_tick even if predicted inputs were neutral, because
        // disconnected_mask_for_tick changes for ticks >= consensus_tick.
        if (consensus_tick < stats_.current_tick) {
            earliest_mispredicted = std::min(earliest_mispredicted, consensus_tick);
        }

        for (u32 p = 0U; p < config_.player_count; ++p) {
            if (p != config_.local_player_index && !peer_disconnected_[p]) {
                send_peer_disconnect(player_index, config_.player_peers[p]);
            }
        }
    } else if (reporter_slot < config_.player_count) {
        if (proposed_tick == disconnect_tick_[player_index]) {
            peer_disconnect_acks_[player_index] |= static_cast<u8>(1U << reporter_slot);
            if ((reporter_ack_mask & static_cast<u8>(1U << config_.local_player_index)) == 0U) {
                send_peer_disconnect(player_index, reporter_peer);
            }
        } else {
            send_peer_disconnect(player_index, reporter_peer);
        }
    }
}

void RollbackSession::record_confirmed_input(u32 player_index, u32 tick,
                                             const PlayerInputFrame& frame,
                                             u32& earliest_mispredicted) {
    if (player_index >= config_.player_count || tick < stats_.confirmed_tick) {
        return;
    }

    auto& slot = input_history_[player_index][tick % kInputRingSize];
    if (slot.tick == tick && slot.confirmed) {
        return;
    }

    if (tick < stats_.current_tick && slot.tick == tick && slot.predicted &&
        !(slot.predicted_frame == frame)) {
        earliest_mispredicted = std::min(earliest_mispredicted, tick);
    }

    slot.tick = tick;
    slot.confirmed = true;
    slot.predicted = false;
    slot.confirmed_frame = frame;

    if (!has_confirmed_any_[player_index] || tick >= newest_confirmed_tick_[player_index]) {
        has_confirmed_any_[player_index] = true;
        newest_confirmed_tick_[player_index] = tick;
        newest_confirmed_frame_[player_index] = frame;
    }
}

PlayerInputFrame RollbackSession::get_or_predict_input(u32 player_index, u32 tick) {
    auto& slot = input_history_[player_index][tick % kInputRingSize];
    if (slot.tick == tick && slot.confirmed) {
        return slot.confirmed_frame;
    }

    const PlayerInputFrame predicted =
        (peer_disconnected_[player_index] && tick >= disconnect_tick_[player_index])
            ? PlayerInputFrame{}
            : (has_confirmed_any_[player_index] ? newest_confirmed_frame_[player_index]
                                                : PlayerInputFrame{});
    slot.tick = tick;
    slot.confirmed = false;
    slot.predicted = true;
    slot.predicted_frame = predicted;
    return predicted;
}

void RollbackSession::broadcast_local_inputs() {
    broadcast_unconverged_disconnects();

    const u32 lp = config_.local_player_index;
    if (!has_confirmed_any_[lp]) {
        return;
    }

    InputBundlePacket pkt{};
    pkt.player_index = lp;
    pkt.newest_tick = newest_confirmed_tick_[lp];
    pkt.ack_tick = stats_.confirmed_tick;
    pkt.frame_advantage_hint = stats_.frame_advantage;

    u8 count = 0U;
    for (u32 offset = 0U; offset < kMaxRedundantInputs; ++offset) {
        if (pkt.newest_tick < offset) {
            break;
        }
        const u32 t = pkt.newest_tick - offset;
        const auto& slot = input_history_[lp][t % kInputRingSize];
        if (!slot.confirmed || slot.tick != t) {
            break;
        }
        pkt.frames[count++] = slot.confirmed_frame;
    }
    pkt.count = count;
    if (pkt.count == 0U) {
        return;
    }

    encode_input_bundle(pkt, tx_scratch_);
    const PeerId local_peer = transport_.local_peer_id();
    for (u32 p = 0U; p < config_.player_count; ++p) {
        const PeerId target_peer = config_.player_peers[p];
        if (p != lp && !peer_disconnected_[p] && target_peer != kInvalidPeerId &&
            target_peer != local_peer) {
            (void)transport_.send_unreliable(target_peer, tx_scratch_);
        }
    }
}

void RollbackSession::check_desync_for_tick(u32 tick) {
    if (!all_disconnects_converged()) {
        return;
    }
    const auto local_it = local_checksums_.find(tick);
    const auto remote_it = remote_checksums_.find(tick);
    if (local_it == local_checksums_.end() || remote_it == remote_checksums_.end()) {
        return;
    }
    for (const u64 remote_hash : remote_it->second) {
        if (remote_hash != local_it->second) {
            ++stats_.desync_count;
        }
    }
    remote_checksums_.erase(remote_it);
}

void RollbackSession::flush_pending_checksums() {
    if (!all_disconnects_converged() || remote_checksums_.empty()) {
        return;
    }
    std::vector<u32> ready_ticks{};
    ready_ticks.reserve(remote_checksums_.size());
    for (const auto& [tick, hashes] : remote_checksums_) {
        (void)hashes;
        if (local_checksums_.find(tick) != local_checksums_.end()) {
            ready_ticks.push_back(tick);
        }
    }
    for (const u32 tick : ready_ticks) {
        check_desync_for_tick(tick);
    }
}

void RollbackSession::advance_confirmed_ticks() {
    if (!all_disconnects_converged()) {
        return;
    }
    flush_pending_checksums();
    while (stats_.confirmed_tick < stats_.current_tick) {
        const u32 t = stats_.confirmed_tick;
        bool all_confirmed = true;
        for (u32 p = 0U; p < config_.player_count; ++p) {
            const auto& slot = input_history_[p][t % kInputRingSize];
            if (!slot.confirmed || slot.tick != t) {
                all_confirmed = false;
                break;
            }
        }
        if (!all_confirmed) {
            break;
        }

        if (config_.checksum_interval > 0U && t > 0U &&
            (t % config_.checksum_interval == 0U)) {
            if (const StateSnapshot* snap = snapshots_.find(t)) {
                local_checksums_[t] = snap->hash;
                check_desync_for_tick(t);

                ChecksumPacket cp{.tick = t, .state_hash = snap->hash};
                encode_checksum(cp, tx_scratch_);
                const PeerId local_peer = transport_.local_peer_id();
                for (u32 p = 0U; p < config_.player_count; ++p) {
                    const PeerId target_peer = config_.player_peers[p];
                    if (p != config_.local_player_index && !peer_disconnected_[p] &&
                        target_peer != kInvalidPeerId && target_peer != local_peer) {
                        (void)transport_.send_unreliable(target_peer, tx_scratch_);
                    }
                }
            }
        }

        ++stats_.confirmed_tick;
    }
}

void RollbackSession::poll_network(f32 dt) {
    if (dt > 0.0F) {
        for (u32 p = 0U; p < config_.player_count; ++p) {
            if (p != config_.local_player_index && !peer_disconnected_[p]) {
                peer_silence_s_[p] += dt;
            }
        }
    }

    rx_scratch_.clear();
    transport_.poll_packets(rx_scratch_);

    u32 earliest_mispredicted = stats_.current_tick;

    for (const auto& net_pkt : rx_scratch_) {
        const PacketType type = peek_packet_type(net_pkt.payload);
        if (type == PacketType::InputBundle) {
            InputBundlePacket bundle{};
            if (!decode_input_bundle(net_pkt.payload, bundle)) {
                continue;
            }
            if (bundle.player_index >= config_.player_count ||
                bundle.player_index == config_.local_player_index ||
                peer_disconnected_[bundle.player_index]) {
                continue;
            }
            const PeerId expected_peer = config_.player_peers[bundle.player_index];
            if (expected_peer != kInvalidPeerId && net_pkt.from_peer != expected_peer) {
                continue;
            }
            peer_silence_s_[bundle.player_index] = 0.0F;
            for (u8 i = 0U; i < bundle.count; ++i) {
                if (bundle.newest_tick < i) {
                    break;
                }
                const u32 t = bundle.newest_tick - i;
                record_confirmed_input(bundle.player_index, t, bundle.frames[i],
                                       earliest_mispredicted);
            }
        } else if (type == PacketType::Checksum) {
            ChecksumPacket cp{};
            if (decode_checksum(net_pkt.payload, cp)) {
                u32 sender_slot = config_.player_count;
                for (u32 p = 0U; p < config_.player_count; ++p) {
                    if (p != config_.local_player_index &&
                        config_.player_peers[p] == net_pkt.from_peer) {
                        sender_slot = p;
                        break;
                    }
                }
                if (sender_slot < config_.player_count && !peer_disconnected_[sender_slot]) {
                    peer_silence_s_[sender_slot] = 0.0F;
                    remote_checksums_[cp.tick].push_back(cp.state_hash);
                    check_desync_for_tick(cp.tick);
                }
            }
        } else if (type == PacketType::Heartbeat) {
            HeartbeatPacket hb{};
            if (decode_heartbeat(net_pkt.payload, hb)) {
                for (u32 p = 0U; p < config_.player_count; ++p) {
                    if (p != config_.local_player_index &&
                        config_.player_peers[p] == net_pkt.from_peer) {
                        peer_silence_s_[p] = 0.0F;
                        break;
                    }
                }
            }
        } else if (type == PacketType::LeaveRoom) {
            LeaveRoomPacket lv{};
            if (decode_leave_room(net_pkt.payload, lv) &&
                lv.player_slot < config_.player_count &&
                lv.player_slot != config_.local_player_index &&
                config_.player_peers[lv.player_slot] == net_pkt.from_peer) {
                apply_peer_disconnect(lv.player_slot, first_unconfirmed_tick(lv.player_slot), 0U,
                                      kInvalidPeerId, earliest_mispredicted);
            }
        } else if (type == PacketType::PeerDisconnect) {
            PeerDisconnectPacket pd{};
            if (decode_peer_disconnect(net_pkt.payload, pd) &&
                pd.player_slot < config_.player_count &&
                pd.player_slot != config_.local_player_index) {
                u32 sender_slot = config_.player_count;
                for (u32 p = 0U; p < config_.player_count; ++p) {
                    if (p != config_.local_player_index &&
                        config_.player_peers[p] == net_pkt.from_peer) {
                        sender_slot = p;
                        peer_silence_s_[p] = 0.0F;
                        break;
                    }
                }
                if (sender_slot < config_.player_count && !peer_disconnected_[sender_slot] &&
                    sender_slot != pd.player_slot && pd.disconnect_tick != kNoDisconnectTick &&
                    pd.disconnect_tick >= oldest_rollback_tick()) {
                    apply_peer_disconnect(pd.player_slot, pd.disconnect_tick, pd.ack_mask,
                                          net_pkt.from_peer, earliest_mispredicted);
                }
            }
        } else if (type == PacketType::ReturnToLobby) {
            ReturnToLobbyPacket rtl{};
            if (decode_return_to_lobby(net_pkt.payload, rtl) &&
                (config_.host_peer == kInvalidPeerId || net_pkt.from_peer == config_.host_peer)) {
                return_to_lobby_received_ = true;
                return_stage_id_ = rtl.stage_id;
                return_mode_flags_ = rtl.mode_flags;
            }
        }
    }

    if (config_.disconnect_timeout_s > 0.0F) {
        for (u32 p = 0U; p < config_.player_count; ++p) {
            if (p != config_.local_player_index && !peer_disconnected_[p] &&
                peer_silence_s_[p] >= config_.disconnect_timeout_s) {
                apply_peer_disconnect(p, first_unconfirmed_tick(p), 0U, kInvalidPeerId,
                                      earliest_mispredicted);
            }
        }
    }

    if (earliest_mispredicted < stats_.current_tick) {
        if (snapshots_.load(earliest_mispredicted, sim_)) {
            const u32 depth = stats_.current_tick - earliest_mispredicted;
            ++stats_.rollback_count;
            stats_.max_rollback_depth = std::max(stats_.max_rollback_depth, depth);

            std::array<PlayerInputFrame, kMaxSupportedPlayers> tick_inputs{};
            for (u32 t = earliest_mispredicted; t < stats_.current_tick; ++t) {
                (void)snapshots_.save(t, sim_);
                for (u32 p = 0U; p < config_.player_count; ++p) {
                    tick_inputs[p] = get_or_predict_input(p, t);
                }
                sim_.advance_tick_with_context(
                    TickContext{.tick = t,
                                .is_resimulating = true,
                                .disconnected_mask = disconnected_mask_for_tick(t)},
                    std::span<const PlayerInputFrame>(tick_inputs.data(), config_.player_count));
                ++stats_.resimulated_ticks;
            }
        }
    }

    advance_confirmed_ticks();

    // Estimate frame advantage relative to slowest connected remote peer.
    u32 min_remote_tick = stats_.current_tick;
    bool has_remote = false;
    for (u32 p = 0U; p < config_.player_count; ++p) {
        if (p == config_.local_player_index || peer_disconnected_[p]) {
            continue;
        }
        const u32 remote_tick = has_confirmed_any_[p] ? newest_confirmed_tick_[p] : 0U;
        if (!has_remote || remote_tick < min_remote_tick) {
            min_remote_tick = remote_tick;
            has_remote = true;
        }
    }
    stats_.frame_advantage = has_remote ? (static_cast<i32>(stats_.current_tick) -
                                           static_cast<i32>(min_remote_tick))
                                        : 0;
}

bool RollbackSession::advance_frame(const PlayerInputFrame& local_input, f32 dt) {
    poll_network(dt);

    const u32 target_tick = stats_.current_tick + config_.input_delay;
    u32 unused_mispredict = stats_.current_tick;
    for (u32 p = 0U; p < config_.player_count; ++p) {
        if (peer_disconnected_[p] && stats_.current_tick >= disconnect_tick_[p]) {
            record_confirmed_input(p, stats_.current_tick, PlayerInputFrame{}, unused_mispredict);
        }
        if (peer_disconnected_[p] && target_tick >= disconnect_tick_[p]) {
            record_confirmed_input(p, target_tick, PlayerInputFrame{}, unused_mispredict);
        }
    }
    advance_confirmed_ticks();

    if ((stats_.current_tick - stats_.confirmed_tick) >= config_.max_rollback_frames) {
        broadcast_local_inputs();
        ++stats_.stall_frames;
        return false;
    }

    record_confirmed_input(config_.local_player_index, target_tick, local_input,
                           unused_mispredict);
    broadcast_local_inputs();

    (void)snapshots_.save(stats_.current_tick, sim_);

    std::array<PlayerInputFrame, kMaxSupportedPlayers> tick_inputs{};
    for (u32 p = 0U; p < config_.player_count; ++p) {
        tick_inputs[p] = get_or_predict_input(p, stats_.current_tick);
    }

    sim_.advance_tick_with_context(
        TickContext{.tick = stats_.current_tick,
                    .is_resimulating = false,
                    .disconnected_mask = disconnected_mask_for_tick(stats_.current_tick)},
        std::span<const PlayerInputFrame>(tick_inputs.data(), config_.player_count));
    ++stats_.current_tick;

    advance_confirmed_ticks();
    return true;
}

}  // namespace wope::net
