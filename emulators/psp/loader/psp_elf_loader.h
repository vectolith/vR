#pragma once

#include "psp_memory.h"

#include <cstdint>
#include <span>

namespace vr::psp {

enum class PspElfLoadStatus : std::uint8_t {
    Ok,
    InvalidArgument,
    InvalidHeader,
    UnsupportedMachine,
    InvalidProgramHeader,
    UnmappedSegment,
    EntryPointNotLoaded
};

struct PspElfLoadResult {
    std::uint32_t entry_point{0};
    std::uint32_t loaded_segments{0};
    std::uint64_t loaded_bytes{0};
};

class PspElfLoader {
public:
    // Loads ELF32 little-endian MIPS PT_LOAD segments only. PRX relocations,
    // imports/exports, module startup, and PSP HLE are deliberately out of scope.
    [[nodiscard]] PspElfLoadStatus load(
        std::span<const std::uint8_t> image,
        PspMemory& memory,
        PspElfLoadResult& result) const;
};

} // namespace vr::psp
