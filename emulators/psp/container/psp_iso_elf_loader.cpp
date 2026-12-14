#include "psp_iso_elf_loader.h"

#include "psp_prx.h"

#include <vector>

namespace vr::psp {
namespace {
PspIsoElfLoadStatus map_iso_status(PspIsoStatus status) {
    switch (status) {
    case PspIsoStatus::Ok: return PspIsoElfLoadStatus::Ok;
    case PspIsoStatus::NotFound: return PspIsoElfLoadStatus::NotFound;
    case PspIsoStatus::IsDirectory:
    case PspIsoStatus::NotDirectory: return PspIsoElfLoadStatus::IsDirectory;
    case PspIsoStatus::OutOfRange:
    case PspIsoStatus::StorageFailure: return PspIsoElfLoadStatus::StorageFailure;
    default: return PspIsoElfLoadStatus::InvalidImage;
    }
}
} // namespace

PspIsoElfLoadStatus PspIsoElfLoader::load(
    const PspIso9660Image& iso,
    std::string_view path,
    PspMemory& memory,
    PspElfLoadResult& result,
    const PspKirkKeys* keys) const {
    result = {};

    std::uint32_t executable_size = 0;
    const auto size_status = iso.file_size(path, executable_size);
    if (size_status != PspIsoStatus::Ok) return map_iso_status(size_status);
    if (executable_size > kMaxExecutableBytes) {
        return PspIsoElfLoadStatus::ExecutableTooLarge;
    }

    std::vector<std::uint8_t> executable(executable_size);
    std::uint32_t bytes_read = 0;
    const auto read_status = iso.read_file(path, executable, bytes_read);
    if (read_status != PspIsoStatus::Ok) return map_iso_status(read_status);
    if (bytes_read != executable_size) return PspIsoElfLoadStatus::StorageFailure;

    // The executable in a retail image is a "~PSP" container, so hand both
    // shapes to the PRX loader, which forwards a bare ELF unchanged.
    PspPrxLoader prx_loader;
    PspPrxResult prx{};
    switch (prx_loader.load(executable, memory, PspElfModuleOptions{}, {}, prx, keys)) {
    case PspPrxStatus::Ok:
        result.entry_point = prx.module.entry_point;
        result.loaded_segments = prx.module.loaded_segments;
        result.loaded_bytes = prx.module.loaded_bytes;
        return PspIsoElfLoadStatus::Ok;
    case PspPrxStatus::EncryptedElf:
        result = {};
        return PspIsoElfLoadStatus::EncryptedElf;
    case PspPrxStatus::InvalidArgument:
    case PspPrxStatus::Truncated:
        result = {};
        return PspIsoElfLoadStatus::StorageFailure;
    default:
        result = {};
        return PspIsoElfLoadStatus::InvalidElf;
    }
}

} // namespace vr::psp
