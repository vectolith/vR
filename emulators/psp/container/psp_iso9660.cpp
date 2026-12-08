#include "psp_iso9660.h"

#include <algorithm>
#include <cctype>
#include <utility>

namespace vr::psp {
namespace {
constexpr std::size_t kPvdOffset = 16u * PspIso9660Image::kSectorSize;
constexpr std::size_t kRootRecordOffset = 156u;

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

bool parse_record(std::span<const std::uint8_t> record, PspIsoEntry& entry) {
    if (record.size() < 34 || record[0] < 34 || record[0] > record.size()) return false;
    std::uint32_t extent = 0, size = 0;
    if (!read_u32(record, 2, extent) || !read_u32(record, 10, size)) return false;
    const auto name_length = record[32];
    if (name_length == 0 || static_cast<std::size_t>(33u + name_length) > record[0]) return false;

    entry.extent_sector = extent;
    entry.size = size;
    entry.directory = (record[25] & 0x02u) != 0u;
    if (name_length == 1 && (record[33] == 0u || record[33] == 1u)) {
        entry.name = record[33] == 0u ? "." : "..";
    } else {
        entry.name.assign(reinterpret_cast<const char*>(record.data() + 33), name_length);
        const auto version = entry.name.find(';');
        if (version != std::string::npos) entry.name.resize(version);
    }
    return true;
}

bool equal_name(std::string_view lhs, std::string_view rhs) {
    if (lhs.size() != rhs.size()) return false;
    for (std::size_t i = 0; i < lhs.size(); ++i) {
        if (std::toupper(static_cast<unsigned char>(lhs[i])) !=
            std::toupper(static_cast<unsigned char>(rhs[i]))) return false;
    }
    return true;
}

std::uint64_t byte_offset(const PspIsoEntry& entry) {
    return static_cast<std::uint64_t>(entry.extent_sector) * PspIso9660Image::kSectorSize;
}
} // namespace

PspIsoStatus PspIso9660Image::open(std::span<const std::uint8_t> image) {
    image_ = {};
    root_ = {};
    opened_ = false;
    if (image.data() == nullptr || image.size() < kPvdOffset + kSectorSize) {
        return PspIsoStatus::InvalidArgument;
    }

    const auto pvd = image.subspan(kPvdOffset, kSectorSize);
    if (pvd[0] != 1u || pvd[1] != 'C' || pvd[2] != 'D' ||
        pvd[3] != '0' || pvd[4] != '0' || pvd[5] != '1' || pvd[6] != 1u) {
        return PspIsoStatus::InvalidVolumeDescriptor;
    }

    std::uint16_t block_size = 0;
    if (!read_u16(pvd, 128, block_size) || block_size != kSectorSize) {
        return PspIsoStatus::UnsupportedBlockSize;
    }

    const auto root_record_length = pvd[kRootRecordOffset];
    if (root_record_length < 34u || root_record_length > pvd.size() - kRootRecordOffset) {
        return PspIsoStatus::InvalidDirectoryRecord;
    }
    if (!parse_record(pvd.subspan(kRootRecordOffset, root_record_length), root_) ||
        !root_.directory) return PspIsoStatus::InvalidDirectoryRecord;

    image_ = image;
    opened_ = true;
    return PspIsoStatus::Ok;
}

PspIsoStatus PspIso9660Image::read_directory(
    const PspIsoEntry& directory, std::vector<PspIsoEntry>& entries) const {
    entries.clear();
    if (!opened_) return PspIsoStatus::InvalidArgument;
    if (!directory.directory) return PspIsoStatus::NotDirectory;

    const auto offset = byte_offset(directory);
    if (offset > image_.size() || directory.size > image_.size() - offset) {
        return PspIsoStatus::OutOfRange;
    }

    const auto bytes = image_.subspan(static_cast<std::size_t>(offset), directory.size);
    std::size_t cursor = 0;
    while (cursor < bytes.size()) {
        const auto record_length = bytes[cursor];
        if (record_length == 0u) {
            const auto next_sector = ((cursor / kSectorSize) + 1u) * kSectorSize;
            cursor = std::min(next_sector, bytes.size());
            continue;
        }
        if (record_length > bytes.size() - cursor ||\n            record_length > kSectorSize - (cursor % kSectorSize)) {\n            return PspIsoStatus::InvalidDirectoryRecord;\n        }

        PspIsoEntry entry{};
        if (!parse_record(bytes.subspan(cursor, record_length), entry)) {
            return PspIsoStatus::InvalidDirectoryRecord;
        }
        if (entry.name != "." && entry.name != "..") entries.push_back(std::move(entry));
        cursor += record_length;
    }
    return PspIsoStatus::Ok;
}

PspIsoStatus PspIso9660Image::find_entry(
    std::string_view path, PspIsoEntry& entry) const {
    if (!opened_) return PspIsoStatus::InvalidArgument;
    while (!path.empty() && (path.front() == '/' || path.front() == '\\')) path.remove_prefix(1);
    if (path.empty()) { entry = root_; return PspIsoStatus::Ok; }

    PspIsoEntry current = root_;
    while (!path.empty()) {
        const auto separator = path.find_first_of("/\\");
        const auto component = path.substr(0, separator);
        if (component.empty()) return PspIsoStatus::InvalidDirectoryRecord;
        std::vector<PspIsoEntry> children;
        const auto status = read_directory(current, children);
        if (status != PspIsoStatus::Ok) return status;

        const auto found = std::find_if(children.begin(), children.end(),
            [component](const PspIsoEntry& candidate) {
                return equal_name(candidate.name, component);
            });
        if (found == children.end()) return PspIsoStatus::NotFound;
        current = *found;

        if (separator == std::string_view::npos) {
            entry = current;
            return PspIsoStatus::Ok;
        }
        if (!current.directory) return PspIsoStatus::NotDirectory;
        path.remove_prefix(separator + 1u);
    }
    entry = current;
    return PspIsoStatus::Ok;
}

PspIsoStatus PspIso9660Image::list_directory(
    std::string_view path, std::vector<PspIsoEntry>& entries) const {
    PspIsoEntry directory{};
    const auto status = find_entry(path, directory);
    if (status != PspIsoStatus::Ok) { entries.clear(); return status; }
    return read_directory(directory, entries);
}

PspIsoStatus PspIso9660Image::read_file(
    std::string_view path, std::span<const std::uint8_t>& contents) const {
    contents = {};
    PspIsoEntry file{};
    const auto status = find_entry(path, file);
    if (status != PspIsoStatus::Ok) return status;
    if (file.directory) return PspIsoStatus::IsDirectory;

    const auto offset = byte_offset(file);
    if (offset > image_.size() || file.size > image_.size() - offset) {
        return PspIsoStatus::OutOfRange;
    }
    contents = image_.subspan(static_cast<std::size_t>(offset), file.size);
    return PspIsoStatus::Ok;
}

} // namespace vr::psp
