#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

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
    OutOfRange
};

struct PspIsoEntry {
    std::string name;
    std::uint32_t extent_sector{0};
    std::uint32_t size{0};
    bool directory{false};
};

class PspIso9660Image {
public:
    // The current reader is a zero-copy view over a caller-owned memory image.
    // The backing bytes must outlive this object; production storage adapters
    // should provide random-access reads instead of copying large disc images.
    static constexpr std::uint32_t kSectorSize = 2048;

    [[nodiscard]] PspIsoStatus open(std::span<const std::uint8_t> image);
    [[nodiscard]] PspIsoStatus list_directory(
        std::string_view path, std::vector<PspIsoEntry>& entries) const;
    [[nodiscard]] PspIsoStatus read_file(
        std::string_view path, std::span<const std::uint8_t>& contents) const;

private:
    [[nodiscard]] PspIsoStatus find_entry(
        std::string_view path, PspIsoEntry& entry) const;
    [[nodiscard]] PspIsoStatus read_directory(
        const PspIsoEntry& directory, std::vector<PspIsoEntry>& entries) const;

    std::span<const std::uint8_t> image_{};
    PspIsoEntry root_{};
    bool opened_{false};
};

} // namespace vr::psp
