#pragma once

#include "psp_pbp.h"
#include "psp_elf_loader.h"

namespace vr::psp {

enum class PspPbpElfLoadStatus : std::uint8_t {
    Ok,
    InvalidPbp,
    MissingExecutable,
    InvalidElf
};

class PspPbpElfLoader {
public:
    // Supports only an unencrypted DATA.PSP section containing a raw ELF32
    // MIPS image. Commercial/encrypted PRX packages are not supported here.
    [[nodiscard]] PspPbpElfLoadStatus load(
        std::span<const std::uint8_t> pbp_image,
        PspMemory& memory,
        PspElfLoadResult& result) const;
};

} // namespace vr::psp
