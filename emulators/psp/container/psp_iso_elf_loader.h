#pragma once

#include "psp_elf_loader.h"
#include "psp_iso9660.h"

#include <cstdint>
#include <string_view>

namespace vr::psp {

struct PspKirkKeys;

enum class PspIsoElfLoadStatus : std::uint8_t {
    Ok,
    InvalidImage,
    NotFound,
    IsDirectory,
    ExecutableTooLarge,
    StorageFailure,
    InvalidElf,
    // The executable is an encrypted PRX and no usable key material was supplied.
    EncryptedElf
};

class PspIsoElfLoader {
public:
    static constexpr std::uint32_t kMaxExecutableBytes = 64u * 1024u * 1024u;

    // Loads the executable at `path`: a bare ELF32 image or a "~PSP" container,
    // plaintext or, with key material, encrypted.
    [[nodiscard]] PspIsoElfLoadStatus load(
        const PspIso9660Image& iso,
        std::string_view path,
        PspMemory& memory,
        PspElfLoadResult& result,
        const PspKirkKeys* keys = nullptr) const;
};

} // namespace vr::psp
