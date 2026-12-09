#include "psp_iso_elf_loader.h"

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
    PspElfLoadResult& result) const {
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

    PspElfLoader loader;
    if (loader.load(executable, memory, result) != PspElfLoadStatus::Ok) {
        result = {};
        return PspIsoElfLoadStatus::InvalidElf;
    }
    return PspIsoElfLoadStatus::Ok;
}

} // namespace vr::psp
