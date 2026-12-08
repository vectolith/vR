#include "psp_pbp_elf_loader.h"

namespace vr::psp {

PspPbpElfLoadStatus PspPbpElfLoader::load(
    std::span<const std::uint8_t> pbp_image,
    PspMemory& memory,
    PspElfLoadResult& result) const {
    result = {};
    PspPbpInfo pbp{};
    PspPbpParser pbp_parser;
    if (pbp_parser.parse(pbp_image, pbp) != PspPbpStatus::Ok) {
        return PspPbpElfLoadStatus::InvalidPbp;
    }

    const auto executable = pbp.section(pbp_image, PspPbpSection::DataPsp);
    if (executable.empty()) return PspPbpElfLoadStatus::MissingExecutable;

    PspElfLoader elf_loader;
    if (elf_loader.load(executable, memory, result) != PspElfLoadStatus::Ok) {
        result = {};
        return PspPbpElfLoadStatus::InvalidElf;
    }
    return PspPbpElfLoadStatus::Ok;
}

} // namespace vr::psp
