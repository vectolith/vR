#include "psp_pbp_elf_loader.h"

#include "psp_prx.h"

namespace vr::psp {

PspPbpElfLoadStatus PspPbpElfLoader::load(
    std::span<const std::uint8_t> pbp_image,
    PspMemory& memory,
    PspElfLoadResult& result,
    const PspKirkKeys* keys) const {
    result = {};
    PspPbpInfo pbp{};
    PspPbpParser pbp_parser;
    if (pbp_parser.parse(pbp_image, pbp) != PspPbpStatus::Ok) {
        return PspPbpElfLoadStatus::InvalidPbp;
    }

    const auto executable = pbp.section(pbp_image, PspPbpSection::DataPsp);
    if (executable.empty()) return PspPbpElfLoadStatus::MissingExecutable;

    // DATA.PSP is a "~PSP" container in every real package, so the PRX path
    // handles the plaintext container and, with keys, the encrypted one.
    PspPrxLoader prx_loader;
    PspPrxResult prx{};
    switch (prx_loader.load(executable, memory, PspElfModuleOptions{}, {}, prx, keys)) {
    case PspPrxStatus::Ok:
        result.entry_point = prx.module.entry_point;
        result.loaded_segments = prx.module.loaded_segments;
        result.loaded_bytes = prx.module.loaded_bytes;
        return PspPbpElfLoadStatus::Ok;
    case PspPrxStatus::EncryptedElf:
        result = {};
        return PspPbpElfLoadStatus::EncryptedElf;
    default:
        result = {};
        return PspPbpElfLoadStatus::InvalidElf;
    }
}

} // namespace vr::psp
