#pragma once

#include "psp_elf_loader.h"
#include "psp_iso9660.h"

#include <cstdint>
#include <string_view>

namespace vr::psp {

enum class PspIsoElfLoadStatus : std::uint8_t {
    Ok,
    InvalidImage,
    NotFound,
    IsDirectory,
    ExecutableTooLarge,
    StorageFailure,
    InvalidElf
};

class PspIsoElfLoader {
public:
    static constexpr std::uint32_t kMaxExecutableBytes = 64u * 1024u * 1024u;

    // Loads a raw ELF32 MIPS executable from a path in an opened ISO image.
    // Encrypted/compressed PRX files are not ELF executables and are rejected.
    [[nodiscard]] PspIsoElfLoadStatus load(
        const PspIso9660Image& iso,
        std::string_view path,
        PspMemory& memory,
        PspElfLoadResult& result) const;
};

} // namespace vr::psp
