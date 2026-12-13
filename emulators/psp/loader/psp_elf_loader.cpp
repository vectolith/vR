#include "psp_elf_loader.h"

#include <limits>
#include <vector>

namespace vr::psp {
namespace {
constexpr std::size_t kElfHeaderSize = 52;
constexpr std::size_t kProgramHeaderSize = 32;
constexpr std::size_t kSectionHeaderSize = 40;
constexpr std::uint32_t kPtLoad = 1;
constexpr std::uint32_t kShtDynamic = 6;

constexpr std::uint32_t kDtNull = 0;
constexpr std::uint32_t kDtRela = 7;
constexpr std::uint32_t kDtRelaSz = 8;
constexpr std::uint32_t kDtRelaEnt = 9;
constexpr std::uint32_t kDtRel = 17;
constexpr std::uint32_t kDtRelSz = 18;
constexpr std::uint32_t kDtRelEnt = 19;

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

struct ProgramHeaderView {
    std::uint32_t kind{0};
    std::uint32_t file_offset{0};
    std::uint32_t virtual_address{0};
    std::uint32_t file_size{0};
    std::uint32_t memory_size{0};
    std::uint32_t flags{0};
    std::uint32_t alignment{0};
};

struct ElfHeaderView {
    std::uint16_t type{0};
    std::uint16_t machine{0};
    std::uint32_t version{0};
    std::uint32_t entry{0};
    std::uint32_t phoff{0};
    std::uint16_t ehsize{0};
    std::uint16_t phentsize{0};
    std::uint16_t phnum{0};
    std::uint32_t shoff{0};
    std::uint16_t shentsize{0};
    std::uint16_t shnum{0};
};

[[nodiscard]] bool parse_header(
    std::span<const std::uint8_t> image, ElfHeaderView& header) {
    if (image.data() == nullptr || image.size() < kElfHeaderSize) return false;
    if (image[0] != 0x7Fu || image[1] != 'E' || image[2] != 'L' || image[3] != 'F' ||
        image[4] != 1u || image[5] != 1u || image[6] != 1u) {
        return false;
    }
    if (!read_u16(image, 16, header.type) || !read_u16(image, 18, header.machine) ||
        !read_u32(image, 20, header.version) || !read_u32(image, 24, header.entry) ||
        !read_u32(image, 28, header.phoff) || !read_u16(image, 40, header.ehsize) ||
        !read_u16(image, 42, header.phentsize) || !read_u16(image, 44, header.phnum) ||
        !read_u32(image, 32, header.shoff) || !read_u16(image, 46, header.shentsize) ||
        !read_u16(image, 48, header.shnum)) {
        return false;
    }
    return true;
}

[[nodiscard]] bool parse_program_header(
    std::span<const std::uint8_t> image, const ElfHeaderView& header,
    std::uint32_t index, ProgramHeaderView& out) {
    const auto offset = static_cast<std::size_t>(header.phoff) +
        static_cast<std::size_t>(index) * header.phentsize;
    if (!read_u32(image, offset, out.kind) || !read_u32(image, offset + 4, out.file_offset) ||
        !read_u32(image, offset + 8, out.virtual_address) ||
        !read_u32(image, offset + 16, out.file_size) ||
        !read_u32(image, offset + 20, out.memory_size) ||
        !read_u32(image, offset + 24, out.flags) ||
        !read_u32(image, offset + 28, out.alignment)) {
        return false;
    }
    return true;
}

[[nodiscard]] bool header_is_sane(const ElfHeaderView& header, std::size_t image_size) {
    // ET_EXEC, ET_DYN, and Sony's PSP PRX ELF type.
    if (header.type != 2u && header.type != 3u && header.type != 0xFFA0u) return false;
    if (header.machine != 8u) return false;
    if (header.version != 1u || header.ehsize < kElfHeaderSize ||
        header.phentsize < kProgramHeaderSize || header.phnum == 0u) {
        return false;
    }
    const std::uint64_t table_end = static_cast<std::uint64_t>(header.phoff) +
        static_cast<std::uint64_t>(header.phentsize) * header.phnum;
    return table_end <= image_size;
}

[[nodiscard]] bool segment_is_sane(
    const ProgramHeaderView& program, std::span<const std::uint8_t> image) {
    if (program.file_size > program.memory_size) return false;
    if (static_cast<std::uint64_t>(program.file_offset) + program.file_size > image.size()) {
        return false;
    }
    if (program.alignment > 1u &&
        (((program.alignment & (program.alignment - 1u)) != 0u) ||
         (((program.virtual_address - program.file_offset) & (program.alignment - 1u)) != 0u))) {
        return false;
    }
    return true;
}

} // namespace

bool install_syscall_stub(
    PspMemory& memory, std::uint32_t address, std::uint32_t service) {
    // addiu $v0, $zero, service : syscall : jr $ra : nop
    const std::uint32_t addiu = 0x24020000u | (service & 0xFFFFu);
    const std::uint32_t syscall = 0x0000000Cu;
    const std::uint32_t jr_ra = 0x03E00008u;
    return memory.write_u32(address, addiu) &&
           memory.write_u32(address + 4u, syscall) &&
           memory.write_u32(address + 8u, jr_ra) &&
           memory.write_u32(address + 12u, 0u);
}

PspElfLoadStatus PspElfLoader::load(
    std::span<const std::uint8_t> image,
    PspMemory& memory,
    PspElfLoadResult& result) const {
    result = {};
    ElfHeaderView header;
    if (image.data() == nullptr || image.size() < kElfHeaderSize) {
        return PspElfLoadStatus::InvalidArgument;
    }
    if (!parse_header(image, header)) return PspElfLoadStatus::InvalidHeader;
    if (header.machine != 8u) return PspElfLoadStatus::UnsupportedMachine;
    if (!header_is_sane(header, image.size())) return PspElfLoadStatus::InvalidHeader;
    if (header.entry == 0u) return PspElfLoadStatus::InvalidHeader;

    std::vector<Segment> segments;
    segments.reserve(header.phnum);
    bool entry_is_loaded = false;
    std::uint64_t total_loaded = 0;

    for (std::uint32_t index = 0; index < header.phnum; ++index) {
        ProgramHeaderView program;
        if (!parse_program_header(image, header, index, program)) {
            return PspElfLoadStatus::InvalidProgramHeader;
        }
        if (program.kind != kPtLoad || program.memory_size == 0u) continue;
        if (!segment_is_sane(program, image)) return PspElfLoadStatus::InvalidProgramHeader;
        if (!memory.contains(program.virtual_address, program.memory_size)) {
            return PspElfLoadStatus::UnmappedSegment;
        }

        const std::uint64_t segment_end =
            static_cast<std::uint64_t>(program.virtual_address) + program.memory_size;
        if ((program.flags & 1u) != 0u && header.entry >= program.virtual_address &&
            static_cast<std::uint64_t>(header.entry) < segment_end) {
            entry_is_loaded = true;
        }
        total_loaded += program.memory_size;
        segments.push_back({program.virtual_address, program.file_offset,
                            program.file_size, program.memory_size});
    }

    if (segments.empty()) return PspElfLoadStatus::InvalidProgramHeader;
    if (!entry_is_loaded) return PspElfLoadStatus::EntryPointNotLoaded;

    for (const auto& segment : segments) {
        if (segment.file_size > 0u &&
            !memory.write_bytes(segment.address, image.data() + segment.file_offset,
                                segment.file_size)) {
            return PspElfLoadStatus::UnmappedSegment;
        }
        const auto zero_size = static_cast<std::size_t>(segment.memory_size - segment.file_size);
        if (zero_size > 0u &&
            !memory.fill_bytes(segment.address + segment.file_size, 0u, zero_size)) {
            return PspElfLoadStatus::UnmappedSegment;
        }
    }

    result.entry_point = header.entry;
    result.loaded_segments = static_cast<std::uint32_t>(segments.size());
    result.loaded_bytes = total_loaded;
    return PspElfLoadStatus::Ok;
}

PspElfLoadStatus PspElfLoader::load_module(
    std::span<const std::uint8_t> image,
    PspMemory& memory,
    const PspElfModuleOptions& options,
    std::span<const PspImportStub> stubs,
    PspElfModuleResult& result) const {
    result = {};
    if (image.data() == nullptr || image.size() < kElfHeaderSize) {
        return PspElfLoadStatus::InvalidArgument;
    }
    ElfHeaderView header;
    if (!parse_header(image, header)) return PspElfLoadStatus::InvalidHeader;
    if (header.machine != 8u) return PspElfLoadStatus::UnsupportedMachine;
    if (!header_is_sane(header, image.size())) return PspElfLoadStatus::InvalidHeader;

    const std::uint32_t base = options.base_address;
    PspSegmentBases bases;
    std::vector<Segment> segments;
    segments.reserve(header.phnum);
    std::uint64_t total_loaded = 0;

    // Validate the whole image before touching guest memory.
    for (std::uint32_t index = 0; index < header.phnum; ++index) {
        ProgramHeaderView program;
        if (!parse_program_header(image, header, index, program)) {
            return PspElfLoadStatus::InvalidProgramHeader;
        }
        if (program.kind != kPtLoad || program.memory_size == 0u) continue;
        if (!segment_is_sane(program, image)) return PspElfLoadStatus::InvalidProgramHeader;
        const std::uint32_t address = program.virtual_address + base;
        if (!memory.contains(address, program.memory_size)) {
            return PspElfLoadStatus::UnmappedSegment;
        }
        if (index < kMaxRelocationSegments) {
            bases.vaddr[index] = address;
            bases.loaded[index] = true;
        }
        total_loaded += program.memory_size;
        segments.push_back({address, program.file_offset, program.file_size, program.memory_size});
    }
    if (segments.empty()) return PspElfLoadStatus::InvalidProgramHeader;

    for (const auto& segment : segments) {
        if (segment.file_size > 0u &&
            !memory.write_bytes(segment.address, image.data() + segment.file_offset,
                                segment.file_size)) {
            return PspElfLoadStatus::UnmappedSegment;
        }
        const auto zero_size = static_cast<std::size_t>(segment.memory_size - segment.file_size);
        if (zero_size > 0u &&
            !memory.fill_bytes(segment.address + segment.file_size, 0u, zero_size)) {
            return PspElfLoadStatus::UnmappedSegment;
        }
    }

    // Dynamic relocations, when the image carries section headers.
    if (options.apply_relocations && header.shoff != 0u && header.shnum != 0u &&
        header.shentsize >= kSectionHeaderSize) {
        const std::uint64_t table_end = static_cast<std::uint64_t>(header.shoff) +
            static_cast<std::uint64_t>(header.shentsize) * header.shnum;
        if (table_end > image.size()) return PspElfLoadStatus::InvalidDynamicSection;

        std::uint32_t rel_offset = 0, rel_size = 0, rela_offset = 0, rela_size = 0;
        bool saw_dynamic = false;

        for (std::uint32_t index = 0; index < header.shnum; ++index) {
            const auto offset = static_cast<std::size_t>(header.shoff) +
                static_cast<std::size_t>(index) * header.shentsize;
            std::uint32_t type = 0, section_offset = 0, section_size = 0;
            if (!read_u32(image, offset + 4, type) || !read_u32(image, offset + 16, section_offset) ||
                !read_u32(image, offset + 20, section_size)) {
                return PspElfLoadStatus::InvalidDynamicSection;
            }
            if (type != kShtDynamic) continue;
            saw_dynamic = true;
            if (static_cast<std::uint64_t>(section_offset) + section_size > image.size()) {
                return PspElfLoadStatus::InvalidDynamicSection;
            }
            for (std::size_t at = section_offset; at + 8 <= section_offset + section_size; at += 8) {
                std::uint32_t tag = 0, value = 0;
                if (!read_u32(image, at, tag) || !read_u32(image, at + 4, value)) {
                    return PspElfLoadStatus::InvalidDynamicSection;
                }
                if (tag == kDtNull) break;
                if (tag == kDtRel) rel_offset = value;
                else if (tag == kDtRelSz) rel_size = value;
                else if (tag == kDtRela) rela_offset = value;
                else if (tag == kDtRelaSz) rela_size = value;
            }
        }

        if (saw_dynamic) {
            std::vector<PspRelocationEntry> entries;
            auto append = [&](std::uint32_t offset, std::uint32_t size, std::size_t stride) {
                if (size == 0u) return true;
                if (static_cast<std::uint64_t>(offset) + size > image.size()) return false;
                for (std::size_t at = offset; at + 8 <= offset + size; at += stride) {
                    std::uint32_t r_offset = 0, r_info = 0;
                    if (!read_u32(image, at, r_offset) || !read_u32(image, at + 4, r_info)) {
                        return false;
                    }
                    entries.push_back({r_offset, r_info});
                }
                return true;
            };
            if (!append(rel_offset, rel_size, 8u) || !append(rela_offset, rela_size, 12u)) {
                return PspElfLoadStatus::InvalidDynamicSection;
            }
            result.dynamic_relocations = static_cast<std::uint32_t>(entries.size());
            result.relocations = apply_relocations(bases, entries, memory);
        }
    }

    if (options.install_stubs) {
        for (const auto& stub : stubs) {
            if (!install_syscall_stub(memory, stub.address, stub.service)) {
                return PspElfLoadStatus::UnmappedSegment;
            }
            ++result.stubs_installed;
        }
    }

    result.entry_point = header.entry + base;
    result.base_address = base;
    result.loaded_segments = static_cast<std::uint32_t>(segments.size());
    result.loaded_bytes = total_loaded;
    return PspElfLoadStatus::Ok;
}

} // namespace vr::psp
