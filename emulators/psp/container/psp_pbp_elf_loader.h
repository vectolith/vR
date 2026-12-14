#pragma once

#include "psp_pbp.h"
#include "psp_elf_loader.h"

namespace vr::psp {

struct PspKirkKeys;

enum class PspPbpElfLoadStatus : std::uint8_t {
    Ok,
    InvalidPbp,
    MissingExecutable,
    InvalidElf,
    // DATA.PSP is an encrypted PRX and no usable key material was supplied.
    EncryptedElf
};

class PspPbpElfLoader {
public:
    // DATA.PSP is a PRX, so both shapes load: a plaintext PRX or a bare ELF32
    // image. With key material an encrypted PRX is decrypted first.
    [[nodiscard]] PspPbpElfLoadStatus load(
        std::span<const std::uint8_t> pbp_image,
        PspMemory& memory,
        PspElfLoadResult& result,
        const PspKirkKeys* keys = nullptr) const;
};

} // namespace vr::psp
