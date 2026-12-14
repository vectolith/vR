#pragma once

#include "psp_elf_loader.h"

#include <cstdint>
#include <span>

namespace vr::psp {

struct PspKirkKeys;

enum class PspPrxStatus : std::uint8_t {
    Ok,
    InvalidArgument,
    NotPrx,
    Truncated,
        // The container holds an encrypted ELF and no usable key material was
        // supplied, so nothing was decrypted.
    EncryptedElf,
    ElfLoadFailed
};

// The fields vR reads from a "~PSP" container header. A PRX begins with 0x7E 'P'
// 'S' 'P', then a table of offsets; the ELF payload's offset and size sit at 0x24
// and 0x28 and the total container size at 0x2C.
struct PspPrxHeader {
    std::uint32_t elf_offset{0};
    std::uint32_t elf_size{0};
    std::uint32_t total_size{0};
    bool encrypted{false};
};

struct PspPrxResult {
    PspPrxHeader header{};
    PspElfModuleResult module{};
};

// Loads a PRX or a bare ELF into guest memory. A plaintext PRX (the form homebrew
// is built in) and a bare ELF both succeed; an encrypted PRX returns
// kErrorEncryptedModule's status so the caller can say exactly what it hit.
class PspPrxLoader {
public:
    static constexpr std::uint32_t kPrxMagic = 0x5053507Eu;  // "~PSP"
    static constexpr std::uint32_t kElfMagic = 0x464C457Fu;  // "\x7fELF"

    [[nodiscard]] static bool parse_header(std::span<const std::uint8_t> image, PspPrxHeader& header);

        // `keys` carries AES key material for an encrypted ELF body. It is optional:
        // without it an encrypted container reports EncryptedElf and nothing is
        // guessed.
        [[nodiscard]] PspPrxStatus load(std::span<const std::uint8_t> image, PspMemory& memory,
                                        const PspElfModuleOptions& options,
                                        std::span<const PspImportStub> stubs, PspPrxResult& result,
                                        const PspKirkKeys* keys = nullptr) const;
};

} // namespace vr::psp
