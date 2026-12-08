#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "../storage/psp_block_source.h"

namespace vr::psp {

enum class PspIsoStatus : std::uint8_t {
    Ok,
    InvalidArgument,
    InvalidVolumeDescriptor,
    UnsupportedBlockSize,
    InvalidDirectoryRecord,
    NotFound,
    NotDirectory,
    IsDirectory,
    OutOfRange,
    StorageFailure
};

struct PspIsoEntry {
    std::string name;
    std::uint32_t extent_sector{0};
    std::uint32_t size{0};
    bool directory{false};
};

class PspIso9660Image {
public:
    static constexpr std::uint32_t kSectorSize = 2048;
    // Directory records are read into a bounded buffer; larger extents are
    // rejected rather than allocated.
    static constexpr std::uint32_t kMaxDirectoryBytes = 4u * 1024u * 1024u;

    // Random-access source. The source must outlive this object. This is the
    // production path: disc images are read on demand, never fully resident.
    [[nodiscard]] PspIsoStatus open(PspBlockSource& source);

    // Convenience overload over a caller-owned memory image; the bytes must
    // outlive this object. Used for fixtures and small synthetic images.
    [[nodiscard]] PspIsoStatus open(std::span<const std::uint8_t> image);

    [[nodiscard]] PspIsoStatus list_directory(
        std::string_view path, std::vector<PspIsoEntry>& entries) const;

    // Zero-copy view, available only when the image was opened over a memory
    // buffer. General sources must use read_file(...) into a caller buffer.
    [[nodiscard]] PspIsoStatus read_file(
        std::string_view path, std::span<const std::uint8_t>& contents) const;

    // Copies the whole file into buffer. Fails with InvalidArgument when the
    // buffer is smaller than the file.
    [[nodiscard]] PspIsoStatus read_file(
        std::string_view path, std::span<std::uint8_t> buffer,
        std::uint32_t& bytes_read) const;

    [[nodiscard]] PspIsoStatus file_size(std::string_view path, std::uint32_t& size) const;

private:
    [[nodiscard]] PspIsoStatus probe();
    [[nodiscard]] PspIsoStatus read_at(std::uint64_t offset, std::span<std::uint8_t> buffer) const;
    [[nodiscard]] PspIsoStatus find_entry(
        std::string_view path, PspIsoEntry& entry) const;
    [[nodiscard]] PspIsoStatus read_directory(
        const PspIsoEntry& directory, std::vector<PspIsoEntry>& entries) const;

    PspBlockSource* source_{nullptr};
    PspMemoryBlockSource memory_source_{};
    bool memory_view_{false};
    bool opened_{false};
    PspIsoEntry root_{};
};

} // namespace vr::psp
