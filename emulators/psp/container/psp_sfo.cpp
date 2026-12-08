#include "psp_sfo.h"

#include <algorithm>
#include <limits>

namespace vr::psp {
namespace {
constexpr std::size_t kHeaderSize = 20;
constexpr std::size_t kIndexEntrySize = 16;
constexpr std::uint16_t kStringFormat = 0x0204;
constexpr std::uint32_t kMaxSfoEntries = 4096u;

bool read_u16(std::span<const std::uint8_t> bytes, std::size_t offset,
              std::uint16_t& value) noexcept {
    if (offset > bytes.size() || bytes.size() - offset < 2) return false;
    value = static_cast<std::uint16_t>(bytes[offset]) |
            static_cast<std::uint16_t>(static_cast<std::uint16_t>(bytes[offset + 1]) << 8u);
    return true;
}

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

const PspSfoEntry* PspSfoInfo::find(std::string_view key) const noexcept {
    const auto it = std::find_if(entries.begin(), entries.end(),
        [key](const PspSfoEntry& entry) { return entry.key == key; });
    return it == entries.end() ? nullptr : &*it;
}

std::string_view PspSfoInfo::string_value(std::string_view key) const noexcept {
    const auto* entry = find(key);
    if (entry == nullptr || entry->format != kStringFormat || entry->value.empty()) return {};
    const auto* begin = reinterpret_cast<const char*>(entry->value.data());
    std::size_t length = 0;
    while (length < entry->value.size() && begin[length] != '\0') ++length;
    return {begin, length};
}

PspSfoStatus PspSfoParser::parse(
    std::span<const std::uint8_t> image, PspSfoInfo& result) const {
    result = {};
    if (image.data() == nullptr || image.size() < kHeaderSize) return PspSfoStatus::InvalidArgument;
    if (image[0] != 0x00u || image[1] != 'P' || image[2] != 'S' || image[3] != 'F') {
        return PspSfoStatus::InvalidMagic;
    }

    std::uint32_t key_table = 0, data_table = 0, count = 0;
    if (!read_u32(image, 4, result.version) ||
        !read_u32(image, 8, key_table) ||
        !read_u32(image, 12, data_table) ||
        !read_u32(image, 16, count)) return PspSfoStatus::InvalidHeader;

    if (count > kMaxSfoEntries) return PspSfoStatus::InvalidIndexTable;

    const std::uint64_t index_end = static_cast<std::uint64_t>(kHeaderSize) +
        static_cast<std::uint64_t>(count) * kIndexEntrySize;
    if (index_end > key_table || key_table > data_table || data_table > image.size()) {
        return PspSfoStatus::InvalidIndexTable;
    }

    result.entries.reserve(count);
    for (std::uint32_t i = 0; i < count; ++i) {
        const std::size_t offset = kHeaderSize + static_cast<std::size_t>(i) * kIndexEntrySize;
        std::uint16_t key_offset = 0, format = 0;
        std::uint32_t length = 0, max_length = 0, data_offset = 0;
        if (!read_u16(image, offset, key_offset) || !read_u16(image, offset + 2, format) ||
            !read_u32(image, offset + 4, length) ||
            !read_u32(image, offset + 8, max_length) ||
            !read_u32(image, offset + 12, data_offset)) return PspSfoStatus::InvalidIndexTable;

        const std::uint64_t key_position = static_cast<std::uint64_t>(key_table) + key_offset;
        if (key_position >= data_table) return PspSfoStatus::InvalidKey;
        std::size_t key_end = static_cast<std::size_t>(key_position);
        while (key_end < data_table && image[key_end] != 0u) ++key_end;
        if (key_end == data_table || key_end == key_position) return PspSfoStatus::InvalidKey;

        const std::uint64_t value_position = static_cast<std::uint64_t>(data_table) + data_offset;
        if (length > max_length || value_position > image.size() ||
            max_length > image.size() - value_position) return PspSfoStatus::InvalidValue;

        const auto* key_data = reinterpret_cast<const char*>(image.data() + key_position);
        result.entries.push_back({
            std::string_view(key_data, key_end - static_cast<std::size_t>(key_position)),
            format,
            image.subspan(static_cast<std::size_t>(value_position), length)
        });
    }
    return PspSfoStatus::Ok;
}

} // namespace vr::psp
