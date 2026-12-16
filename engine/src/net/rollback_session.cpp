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
      snapshots_(static_cast<usize>(config_.max_rollback_frames) + 8U) {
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
        has_confirmed_any_[player_index] ? newest_confirmed_frame_[player_index]
                                         : PlayerInputFrame{};
    slot.tick = tick;
    slot.confirmed = false;
    slot.predicted = true;
    slot.predicted_frame = predicted;
    return predicted;
}

void RollbackSession::broadcast_local_inputs() {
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
        if (p != lp && target_peer != kInvalidPeerId && target_peer != local_peer) {
            (void)transport_.send_unreliable(target_peer, tx_scratch_);
        }
    }
}

void RollbackSession::check_desync_for_tick(u32 tick) {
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

void RollbackSession::advance_confirmed_ticks() {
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
                    if (p != config_.local_player_index && target_peer != kInvalidPeerId &&
                        target_peer != local_peer) {
                        (void)transport_.send_unreliable(target_peer, tx_scratch_);
                    }
                }
            }
        }

        ++stats_.confirmed_tick;
    }
}

void RollbackSession::poll_network() {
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
                bundle.player_index == config_.local_player_index) {
                continue;
            }
            const PeerId expected_peer = config_.player_peers[bundle.player_index];
            if (expected_peer != kInvalidPeerId && net_pkt.from_peer != expected_peer) {
                continue;
            }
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
                remote_checksums_[cp.tick].push_back(cp.state_hash);
                check_desync_for_tick(cp.tick);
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
                sim_.advance_tick(
                    t, std::span<const PlayerInputFrame>(tick_inputs.data(), config_.player_count));
                ++stats_.resimulated_ticks;
            }
        }
    }

    advance_confirmed_ticks();

    // Estimate frame advantage relative to slowest remote peer.
    u32 min_remote_tick = stats_.current_tick;
    bool has_remote = false;
    for (u32 p = 0U; p < config_.player_count; ++p) {
        if (p == config_.local_player_index) {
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

bool RollbackSession::advance_frame(const PlayerInputFrame& local_input) {
    poll_network();

    if ((stats_.current_tick - stats_.confirmed_tick) >= config_.max_rollback_frames) {
        broadcast_local_inputs();
        ++stats_.stall_frames;
        return false;
    }

    const u32 target_tick = stats_.current_tick + config_.input_delay;
    u32 unused_mispredict = stats_.current_tick;
    record_confirmed_input(config_.local_player_index, target_tick, local_input,
                           unused_mispredict);
    broadcast_local_inputs();

    (void)snapshots_.save(stats_.current_tick, sim_);

    std::array<PlayerInputFrame, kMaxSupportedPlayers> tick_inputs{};
    for (u32 p = 0U; p < config_.player_count; ++p) {
        tick_inputs[p] = get_or_predict_input(p, stats_.current_tick);
    }

    sim_.advance_tick(stats_.current_tick,
                      std::span<const PlayerInputFrame>(tick_inputs.data(), config_.player_count));
    ++stats_.current_tick;

    advance_confirmed_ticks();
    return true;
}

}  // namespace wope::net
