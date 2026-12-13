#pragma once

#include <array>
#include <cstdint>

#include "../memory/psp_memory.h"

namespace vr::psp {

// DMA controller (DMAC) state machine.
//
// The PSP moves most bulk traffic with DMA: display lists into the GE, GE
// output into VRAM, memory-stick reads, and audio blocks. Software programs a
// channel with a source, destination, link mode and trigger, then starts it.
// This models the registers and the transfer semantics; callers drive it by
// writing registers and by ticking it, the same way the hardware runs.
//
// Register offsets are relative to the channel block; each channel occupies
// 0x40 bytes.
class Dmac {
public:
    static constexpr int kChannelCount = 8;
    static constexpr int kChannelStride = 0x40;
    static constexpr std::uint32_t kBase = 0xBC900000u;
    static constexpr std::uint32_t kSize = kChannelCount * kChannelStride + 0x40;

    enum Register : std::uint32_t {
        Src = 0x00,      // source address, low 24 bits used
        Dst = 0x04,      // destination address
        Next = 0x08,     // next linked block address
        Control = 0x0C,  // direction, step, trigger, link
        Tag = 0x10,      // transfer size in bytes (16-bit units on the bus)
        TransferDone = 0x14,
        Status = 0x18,
        Status2 = 0x1C
    };

    // Control bits used by this model.
    static constexpr std::uint32_t kControlFromMemory = 1u << 0;
    static constexpr std::uint32_t kControlStepDecrement = 1u << 1;
    static constexpr std::uint32_t kControlLinkEnabled = 1u << 2;
    static constexpr std::uint32_t kControlTrigger = 1u << 3;
    static constexpr std::uint32_t kControlEnabled = 1u << 31;

    struct Channel {
        std::uint32_t src{0};
        std::uint32_t dst{0};
        std::uint32_t next{0};
        std::uint32_t control{0};
        std::uint32_t tag{0};
        std::uint32_t transfer_done{0};
        bool active{false};
        std::uint32_t remaining{0};
    };

    explicit Dmac(PspMemory& memory);

    void reset() noexcept;

    [[nodiscard]] bool contains(std::uint32_t address) const noexcept;
    [[nodiscard]] bool read_u32(std::uint32_t address, std::uint32_t& value) const noexcept;
    [[nodiscard]] bool write_u32(std::uint32_t address, std::uint32_t value) noexcept;

    // Runs one channel to completion (or one linked block). Returns the number
    // of bytes moved. Returns 0 when the channel is not active.
    std::uint32_t run(int channel);

    // Runs every active channel once. Returns bytes moved in total.
    std::uint32_t run_all();

    [[nodiscard]] const Channel& channel(int index) const noexcept { return channels_[static_cast<std::size_t>(index)]; }
    [[nodiscard]] std::uint32_t bytes_moved() const noexcept { return bytes_moved_; }

private:
    std::uint32_t transfer_block(int index);

    PspMemory& memory_;
    std::array<Channel, kChannelCount> channels_{};
    std::uint32_t bytes_moved_{0};
};

} // namespace vr::psp
