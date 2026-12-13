#include "psp_dmac.h"

#include <cstring>

namespace vr::psp {
namespace {

[[nodiscard]] std::uint32_t mask_address(std::uint32_t address) noexcept {
    return address & 0x1FFFFFFFu;
}

} // namespace

Dmac::Dmac(PspMemory& memory) : memory_(memory) { reset(); }

void Dmac::reset() noexcept {
    channels_ = {};
    bytes_moved_ = 0;
}

bool Dmac::contains(std::uint32_t address) const noexcept {
    return address >= kBase && address < kBase + kSize;
}

bool Dmac::read_u32(std::uint32_t address, std::uint32_t& value) const noexcept {
    if (!contains(address)) {
        return false;
    }
    const std::uint32_t offset = address - kBase;
    if (offset >= static_cast<std::uint32_t>(kChannelCount * kChannelStride)) {
        value = 0;
        return true;
    }
    const int index = static_cast<int>(offset / kChannelStride);
    const std::uint32_t reg = offset % kChannelStride;
    const Channel& channel = channels_[static_cast<std::size_t>(index)];
    switch (reg) {
    case Src: value = channel.src; return true;
    case Dst: value = channel.dst; return true;
    case Next: value = channel.next; return true;
    case Control: value = channel.control; return true;
    case Tag: value = channel.tag; return true;
    case TransferDone: value = channel.transfer_done; return true;
    case Status: value = channel.active ? kControlEnabled : 0u; return true;
    case Status2: value = 0; return true;
    default: value = 0; return true;
    }
}

bool Dmac::write_u32(std::uint32_t address, std::uint32_t value) noexcept {
    if (!contains(address)) {
        return false;
    }
    const std::uint32_t offset = address - kBase;
    if (offset >= static_cast<std::uint32_t>(kChannelCount * kChannelStride)) {
        return true;
    }
    const int index = static_cast<int>(offset / kChannelStride);
    const std::uint32_t reg = offset % kChannelStride;
    Channel& channel = channels_[static_cast<std::size_t>(index)];
    switch (reg) {
    case Src: channel.src = mask_address(value); return true;
    case Dst: channel.dst = mask_address(value); return true;
    case Next: channel.next = mask_address(value); return true;
    case TransferDone: channel.transfer_done = value; return true;
    case Tag:
        channel.tag = value;
        // Low 16 bits are the block length in bytes for linear transfers.
        channel.remaining = value & 0xFFFFu;
        return true;
    case Control:
        channel.control = value;
        if ((value & kControlEnabled) != 0) {
            channel.active = true;
            if (channel.remaining == 0) {
                channel.remaining = channel.tag & 0xFFFFu;
            }
        } else {
            channel.active = false;
        }
        return true;
    case Status:
    case Status2:
        return true;
    default:
        return true;
    }
}

std::uint32_t Dmac::transfer_block(int index) {
    Channel& channel = channels_[static_cast<std::size_t>(index)];
    const std::uint32_t length = channel.remaining != 0 ? channel.remaining : (channel.tag & 0xFFFFu);
    if (length == 0) {
        channel.active = false;
        return 0;
    }

    const bool decrement = (channel.control & kControlStepDecrement) != 0;
    const bool from_memory = (channel.control & kControlFromMemory) != 0;

    std::uint32_t moved = 0;
    for (std::uint32_t i = 0; i < length; ++i) {
        const std::uint32_t source = decrement ? channel.src - i : channel.src + i;
        const std::uint32_t destination = decrement ? channel.dst - i : channel.dst + i;
        std::uint8_t byte = 0;
        if (!memory_.read_u8(mask_address(source), byte)) {
            break;
        }
        if (!memory_.write_u8(mask_address(destination), byte)) {
            break;
        }
        ++moved;
    }

    (void)from_memory;
    channel.transfer_done += moved;
    bytes_moved_ += moved;
    channel.src = decrement ? channel.src - moved : channel.src + moved;
    channel.dst = decrement ? channel.dst - moved : channel.dst + moved;
    channel.remaining = 0;

    if ((channel.control & kControlLinkEnabled) != 0 && channel.next != 0) {
        // Linked mode: the next block descriptor lives at Next.
        std::uint32_t next_src = 0;
        std::uint32_t next_dst = 0;
        std::uint32_t next_tag = 0;
        const std::uint32_t descriptor = channel.next;
        if (memory_.read_u32(descriptor, next_src) && memory_.read_u32(descriptor + 4u, next_dst) &&
            memory_.read_u32(descriptor + 8u, next_tag)) {
            channel.src = mask_address(next_src);
            channel.dst = mask_address(next_dst);
            channel.next = mask_address(next_tag >> 16);
            channel.remaining = next_tag & 0xFFFFu;
        } else {
            channel.active = false;
        }
    } else {
        channel.active = false;
        channel.control &= ~kControlEnabled;
    }
    return moved;
}

std::uint32_t Dmac::run(int index) {
    if (index < 0 || index >= kChannelCount) {
        return 0;
    }
    Channel& channel = channels_[static_cast<std::size_t>(index)];
    if (!channel.active) {
        return 0;
    }
    return transfer_block(index);
}

std::uint32_t Dmac::run_all() {
    std::uint32_t total = 0;
    for (int i = 0; i < kChannelCount; ++i) {
        total += run(i);
    }
    return total;
}

} // namespace vr::psp
