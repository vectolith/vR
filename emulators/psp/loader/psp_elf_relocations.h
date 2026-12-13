#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <vector>

#include "../memory/psp_memory.h"

namespace vr::psp {

inline constexpr std::size_t kMaxRelocationSegments = 8;

// A single ELF/PRX relocation table entry. r_info is packed the way the PSP
// linker emits it: bits 16..23 select the segment the addend comes from,
// bits 8..15 the segment the relocation is applied to, and bits 0..3 the type.
struct PspRelocationEntry {
    std::uint32_t offset{0};
    std::uint32_t info{0};
};

// Where each PT_LOAD (and SCE data section) ended up in guest memory, indexed by
// the segment selector stored in a relocation's r_info. Entries are zero for
// segments the image never defined.
struct PspSegmentBases {
    std::array<std::uint32_t, kMaxRelocationSegments> vaddr{};
    std::array<bool, kMaxRelocationSegments> loaded{};
    // Relva segments (misspelled by Sony as "relative") that carry addends.
    std::array<std::uint32_t, kMaxRelocationSegments> addend{};

    [[nodiscard]] static std::uint32_t readwrite(std::uint32_t info) noexcept {
        return (info >> 8u) & 0xFFu;
    }
    [[nodiscard]] static std::uint32_t relative(std::uint32_t info) noexcept {
        return (info >> 16u) & 0xFFu;
    }
    [[nodiscard]] static std::uint32_t type(std::uint32_t info) noexcept {
        return info & 0xFu;
    }
};

struct PspRelocationResult {
    std::uint32_t applied{0};
    std::uint32_t skipped{0};
    // HI16 relocations with no usable LO16 partner. Their instruction is left
    // untouched rather than guessed at, matching hardware-correct behaviour.
    std::uint32_t unpaired_hi16{0};
    std::uint32_t unknown_type{0};

    [[nodiscard]] bool any_failure() const noexcept {
        return skipped != 0 || unpaired_hi16 != 0 || unknown_type != 0;
    }
};

// Applies MIPS32 relocation types 32, 26, HI16, LO16, GPREL16 and 16 exactly as
// the Allegrex linker and the PSP loader expect. GPREL16 is a no-op on this
// target, matching the hardware's behaviour of not touching GP-relative
// immediates at load time.
[[nodiscard]] PspRelocationResult apply_relocations(
    const PspSegmentBases& segments,
    std::span<const PspRelocationEntry> relocations,
    PspMemory& memory);

} // namespace vr::psp
