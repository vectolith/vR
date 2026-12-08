#include "psp_elf_loader.h"

#include <limits>
#include <vector>

namespace vr::psp {
namespace {
constexpr std::size_t kElfHeaderSize = 52;
constexpr std::size_t kProgramHeaderSize = 32;
constexpr std::uint32_t kPtLoad = 1;

bool read_u16(std::span<const std::uint8_t> bytes, std::size_t offset, std::uint16_t& value) {
    if (offset > bytes.size() || bytes.size() - offset < 2) return false;
    value = static_cast<std::uint16_t>(bytes[offset]) |
            static_cast<std::uint16_t>(static_cast<std::uint16_t>(bytes[offset + 1]) << 8u);
    return true;
}

bool read_u32(std::span<const std::uint8_t> bytes, std::size_t offset, std::uint32_t& value) {
    if (offset > bytes.size() || bytes.size() - offset < 4) return false;
    value = static_cast<std::uint32_t>(bytes[offset]) |
            (static_cast<std::uint32_t>(bytes[offset + 1]) << 8u) |
            (static_cast<std::uint32_t>(bytes[offset + 2]) << 16u) |
            (static_cast<std::uint32_t>(bytes[offset + 3]) << 24u);
    return true;
}

struct Segment {
    std::uint32_t address;
    std::uint32_t file_offset;
    std::uint32_t file_size;
    std::uint32_t memory_size;
};
} // namespace

PspElfLoadStatus PspElfLoader::load(
    std::span<const std::uint8_t> image,
    PspMemory& memory,
    PspElfLoadResult& result) const {
    result = {};
    if (image.data() == nullptr || image.size() < kElfHeaderSize) {
        return PspElfLoadStatus::InvalidArgument;
    }

    if (image[0] != 0x7Fu || image[1] != 'E' || image[2] != 'L' || image[3] != 'F' ||
        image[4] != 1u || image[5] != 1u || image[6] != 1u) {
        return PspElfLoadStatus::InvalidHeader;
    }

    std::uint16_t type = 0;
    std::uint16_t machine = 0;
    std::uint32_t version = 0;
    std::uint32_t entry = 0;
    std::uint32_t phoff = 0;
    std::uint16_t ehsize = 0;
    std::uint16_t phentsize = 0;
    std::uint16_t phnum = 0;
    if (!read_u16(image, 16, type) || !read_u16(image, 18, machine) ||
        !read_u32(image, 20, version) || !read_u32(image, 24, entry) ||
        !read_u32(image, 28, phoff) || !read_u16(image, 40, ehsize) ||
        !read_u16(image, 42, phentsize) || !read_u16(image, 44, phnum)) {
        return PspElfLoadStatus::InvalidHeader;
    }

    // ET_EXEC, ET_DYN, and Sony's PSP PRX ELF type.
    if (type != 2u && type != 3u && type != 0xFFA0u) return PspElfLoadStatus::InvalidHeader;
    if (machine != 8u) return PspElfLoadStatus::UnsupportedMachine;
    if (version != 1u || ehsize < kElfHeaderSize || phentsize < kProgramHeaderSize || phnum == 0u) {
        return PspElfLoadStatus::InvalidHeader;
    }

    const std::uint64_t table_end = static_cast<std::uint64_t>(phoff) +
        static_cast<std::uint64_t>(phentsize) * phnum;
    if (table_end > image.size()) return PspElfLoadStatus::InvalidProgramHeader;

    std::vector<Segment> segments;
    segments.reserve(phnum);
    bool entry_is_loaded = false;
    std::uint64_t total_loaded = 0;

    for (std::uint32_t index = 0; index < phnum; ++index) {
        const auto offset = static_cast<std::size_t>(phoff) +
            static_cast<std::size_t>(index) * phentsize;
        std::uint32_t kind = 0;
        std::uint32_t file_offset = 0;
        std::uint32_t virtual_address = 0;
        std::uint32_t file_size = 0;
        std::uint32_t memory_size = 0;
        std::uint32_t flags = 0;
        std::uint32_t alignment = 0;
        if (!read_u32(image, offset, kind) || !read_u32(image, offset + 4, file_offset) ||
            !read_u32(image, offset + 8, virtual_address) ||
            !read_u32(image, offset + 16, file_size) ||
            !read_u32(image, offset + 20, memory_size) ||
            !read_u32(image, offset + 24, flags) ||
            !read_u32(image, offset + 28, alignment)) {
            return PspElfLoadStatus::InvalidProgramHeader;
        }
        if (kind != kPtLoad || memory_size == 0u) continue;
        if (file_size > memory_size ||
            static_cast<std::uint64_t>(file_offset) + file_size > image.size()) {
            return PspElfLoadStatus::InvalidProgramHeader;
        }
        if (alignment > 1u && ((alignment & (alignment - 1u)) != 0u ||
            ((virtual_address - file_offset) & (alignment - 1u)) != 0u)) {
            return PspElfLoadStatus::InvalidProgramHeader;
        }
        if (!memory.contains(virtual_address, memory_size)) return PspElfLoadStatus::UnmappedSegment;

        const std::uint64_t segment_end = static_cast<std::uint64_t>(virtual_address) + memory_size;
        if ((flags & 1u) != 0u && entry >= virtual_address &&
            static_cast<std::uint64_t>(entry) < segment_end) {
            entry_is_loaded = true;
        }
        total_loaded += memory_size;
        segments.push_back({virtual_address, file_offset, file_size, memory_size});
    }

    if (segments.empty()) return PspElfLoadStatus::InvalidProgramHeader;
    if (!entry_is_loaded) return PspElfLoadStatus::EntryPointNotLoaded;

    // Validate every segment before mutating guest memory.
    for (const auto& segment : segments) {
        if (segment.file_size > 0u &&
            !memory.write_bytes(segment.address, image.data() + segment.file_offset, segment.file_size)) {
            return PspElfLoadStatus::UnmappedSegment;
        }
        const auto zero_size = static_cast<std::size_t>(segment.memory_size - segment.file_size);
        if (zero_size > 0u && !memory.fill_bytes(
                segment.address + segment.file_size, 0u, zero_size)) {
            return PspElfLoadStatus::UnmappedSegment;
        }
    }

    result.entry_point = entry;
    result.loaded_segments = static_cast<std::uint32_t>(segments.size());
    result.loaded_bytes = total_loaded;
    return PspElfLoadStatus::Ok;
}

} // namespace vr::psp
