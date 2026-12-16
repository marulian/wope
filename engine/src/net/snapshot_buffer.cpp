#include "wope/net/snapshot_buffer.hpp"

#include <algorithm>

namespace wope::net {

u64 compute_simulation_hash(const ISimulation& sim) {
    std::vector<u8> buffer{};
    ByteWriter writer(buffer);
    sim.save_state(writer);
    return fnv1a_64(buffer);
}

SnapshotBuffer::SnapshotBuffer(usize capacity)
    : slots_(std::max<usize>(1U, capacity)) {}

u64 SnapshotBuffer::save(u32 tick, const ISimulation& sim) {
    auto& slot = slots_[static_cast<usize>(tick) % slots_.size()];
    slot.data.clear();
    ByteWriter writer(slot.data);
    sim.save_state(writer);
    slot.tick = tick;
    slot.hash = fnv1a_64(slot.data);
    slot.valid = true;
    return slot.hash;
}

bool SnapshotBuffer::load(u32 tick, ISimulation& sim) const {
    const StateSnapshot* slot = find(tick);
    if (slot == nullptr) {
        return false;
    }
    ByteReader reader(slot->data);
    return sim.load_state(reader) && reader.ok() && reader.remaining() == 0U;
}

const StateSnapshot* SnapshotBuffer::find(u32 tick) const noexcept {
    const auto& slot = slots_[static_cast<usize>(tick) % slots_.size()];
    if (!slot.valid || slot.tick != tick) {
        return nullptr;
    }
    return &slot;
}

bool SnapshotBuffer::has_tick(u32 tick) const noexcept {
    return find(tick) != nullptr;
}

void SnapshotBuffer::clear() noexcept {
    for (auto& slot : slots_) {
        slot.valid = false;
        slot.tick = 0U;
        slot.hash = 0ULL;
        slot.data.clear();
    }
}

}  // namespace wope::net
