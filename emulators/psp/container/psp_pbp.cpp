#include "psp_pbp.h"

#include <limits>

namespace vr::psp {
namespace {
constexpr std::size_t kHeaderSize = 40;
constexpr std::size_t kOffsetTableStart = 8;
constexpr std::size_t kSectionCount = static_cast<std::size_t>(PspPbpSection::Count);

bool read_u32(std::span<const std::uint8_t> bytes, std::size_t offset,
              std::uint32_t& value) noexcept {
    if (offset > bytes.size() || bytes.size() - offset < 4) return false;
    value = static_cast<std::uint32_t>(bytes[offset]) |
            (static_cast<std::uint32_t>(bytes[offset + 1]) << 8u) |
            (static_cast<std::uint32_t>(bytes[offset + 2]) << 16u) |
            (static_cast<std::uint32_t>(bytes[offset + 3]) << 24u);
    return true;
}
} // namespace

std::span<const std::uint8_t> PspPbpInfo::section(
    std::span<const std::uint8_t> image, PspPbpSection id) const noexcept {
    const auto index = static_cast<std::size_t>(id);
    if (index >= sections.size()) return {};
    const auto range = sections[index];
    if (range.offset > image.size() || range.size > image.size() - range.offset) return {};
    return image.subspan(range.offset, range.size);
}

PspPbpStatus PspPbpParser::parse(
    std::span<const std::uint8_t> image, PspPbpInfo& result) const noexcept {
    result = {};
    if (image.data() == nullptr || image.size() < kHeaderSize) {
        return PspPbpStatus::InvalidArgument;
    }
    if (image.size() > std::numeric_limits<std::uint32_t>::max()) {\n        return PspPbpStatus::InvalidSectionTable;\n    }\n    if (image[0] != 0x00u || image[1] != 'P' || image[2] != 'B' || image[3] != 'P') {
        return PspPbpStatus::InvalidMagic;
    }

    if (!read_u32(image, 4, result.version)) return PspPbpStatus::InvalidHeader;

    std::array<std::uint32_t, kSectionCount> offsets{};
    for (std::size_t i = 0; i < kSectionCount; ++i) {
        if (!read_u32(image, kOffsetTableStart + i * 4, offsets[i])) {
            result = {};
            return PspPbpStatus::InvalidHeader;
        }
        if (offsets[i] < kHeaderSize || offsets[i] > image.size() ||
            (i > 0 && offsets[i] < offsets[i - 1])) {
            result = {};
            return PspPbpStatus::InvalidSectionTable;
        }
    }

    for (std::size_t i = 0; i < kSectionCount; ++i) {
        const std::uint32_t end = (i + 1 < kSectionCount)
            ? offsets[i + 1] : static_cast<std::uint32_t>(image.size());
        result.sections[i] = {offsets[i], end - offsets[i]};
    }
    return PspPbpStatus::Ok;
}

} // namespace vr::psp
