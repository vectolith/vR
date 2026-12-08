#include "psp_block_source.h"

#include <cstring>

namespace vr::psp {

PspMemoryBlockSource::PspMemoryBlockSource(std::span<const std::uint8_t> bytes) noexcept
    : bytes_(bytes) {}

std::uint64_t PspMemoryBlockSource::size() const noexcept {
    return static_cast<std::uint64_t>(bytes_.size());
}

PspStorageStatus PspMemoryBlockSource::read(
    std::uint64_t offset, std::span<std::uint8_t> buffer) const noexcept {
    if (offset > bytes_.size() ||
        static_cast<std::uint64_t>(buffer.size()) > bytes_.size() - offset) {
        return PspStorageStatus::OutOfRange;
    }
    if (buffer.empty()) return PspStorageStatus::Ok;
    std::memcpy(buffer.data(), bytes_.data() + static_cast<std::size_t>(offset), buffer.size());
    return PspStorageStatus::Ok;
}

} // namespace vr::psp
