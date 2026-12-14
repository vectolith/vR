#include "psp_elf_imports.h"

#include "psp_elf_loader.h"

#include <algorithm>
#include <array>
#include <cstring>

namespace vr::psp {
namespace {

constexpr std::size_t kElfHeaderSize = 52;
constexpr std::size_t kProgramHeaderSize = 32;
constexpr std::size_t kSectionHeaderSize = 40;
constexpr std::uint32_t kPtLoad = 1;
constexpr std::size_t kStubHeaderSize = 20;

struct Segment {
    std::uint32_t file_offset{0};
    std::uint32_t virtual_address{0};
    std::uint32_t file_size{0};
};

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

// Translates a virtual address to an offset in the image file using PT_LOAD.
bool virtual_to_file(
    const std::vector<Segment>& segments, std::uint32_t address, std::size_t& offset) {
    for (const Segment& segment : segments) {
        if (address < segment.virtual_address) continue;
        const std::uint64_t delta = address - segment.virtual_address;
        if (delta >= segment.file_size) continue;
        offset = static_cast<std::size_t>(segment.file_offset + delta);
        return true;
    }
    return false;
}

bool address_is_loaded(const std::vector<Segment>& segments, std::uint32_t address) {
    std::size_t offset = 0;
    return virtual_to_file(segments, address, offset);
}

std::string read_name(std::span<const std::uint8_t> image, std::size_t offset) {
    std::string name;
    while (offset < image.size() && image[offset] != 0 && name.size() < 128u) {
        name.push_back(static_cast<char>(image[offset]));
        ++offset;
    }
    return name;
}

} // namespace

PspStubScanStatus scan_import_stubs(
    std::span<const std::uint8_t> image,
    std::vector<PspStubLibrary>& libraries) {
    libraries.clear();
    if (image.data() == nullptr || image.size() < kElfHeaderSize) {
        return PspStubScanStatus::NoSectionTable;
    }

    std::uint32_t phoff = 0;
    std::uint32_t shoff = 0;
    std::uint16_t phnum = 0;
    std::uint16_t shnum = 0;
    std::uint16_t shstrndx = 0;
    if (!read_u32(image, 28u, phoff) || !read_u32(image, 32u, shoff) ||
        !read_u16(image, 44u, phnum) || !read_u16(image, 48u, shnum) ||
        !read_u16(image, 50u, shstrndx)) {
        return PspStubScanStatus::NoSectionTable;
    }
    if (shnum == 0u || shoff == 0u || shstrndx >= shnum) {
        return PspStubScanStatus::NoSectionTable;
    }

    std::vector<Segment> segments;
    for (std::uint16_t i = 0; i < phnum; ++i) {
        const std::size_t base = phoff + static_cast<std::size_t>(i) * kProgramHeaderSize;
        std::uint32_t kind = 0;
        Segment segment;
        if (!read_u32(image, base, kind)) return PspStubScanStatus::NoSectionTable;
        if (kind != kPtLoad) continue;
        if (!read_u32(image, base + 4u, segment.file_offset) ||
            !read_u32(image, base + 8u, segment.virtual_address) ||
            !read_u32(image, base + 16u, segment.file_size)) {
            return PspStubScanStatus::NoSectionTable;
        }
        if (segment.file_size != 0u) segments.push_back(segment);
    }

    // Section name table.
    const std::size_t str_base = shoff + static_cast<std::size_t>(shstrndx) * kSectionHeaderSize;
    std::uint32_t str_offset = 0;
    std::uint32_t str_size = 0;
    if (!read_u32(image, str_base + 16u, str_offset) ||
        !read_u32(image, str_base + 20u, str_size)) {
        return PspStubScanStatus::NoSectionTable;
    }
    if (str_offset > image.size() || str_size > image.size() - str_offset) {
        return PspStubScanStatus::NoSectionTable;
    }
    const auto strings = image.subspan(str_offset, str_size);

    PspStubScanStatus status = PspStubScanStatus::Ok;
    for (std::uint16_t i = 0; i < shnum; ++i) {
        const std::size_t base = shoff + static_cast<std::size_t>(i) * kSectionHeaderSize;
        std::uint32_t name_offset = 0;
        std::uint32_t section_type = 0;
        std::uint32_t section_offset = 0;
        std::uint32_t section_size = 0;
        if (!read_u32(image, base, name_offset) ||
            !read_u32(image, base + 4u, section_type) ||
            !read_u32(image, base + 16u, section_offset) ||
            !read_u32(image, base + 20u, section_size)) {
            status = PspStubScanStatus::MalformedStubEntry;
            continue;
        }
        if (name_offset >= strings.size()) continue;
        if (read_name(strings, name_offset) != ".lib.stub") continue;
        if (section_offset > image.size() || section_size > image.size() - section_offset) {
            status = PspStubScanStatus::MalformedStubEntry;
            continue;
        }

        std::size_t cursor = section_offset;
        const std::size_t limit = section_offset + section_size;
        while (cursor + kStubHeaderSize <= limit) {
            std::uint32_t name_address = 0;
            std::uint16_t import_flags = 0;
            std::uint16_t library_version = 0;
            std::uint16_t stub_count = 0;
            std::uint16_t stub_size_words = 0;
            std::uint32_t nid_table = 0;
            std::uint32_t stub_text = 0;
            if (!read_u32(image, cursor, name_address) ||
                !read_u16(image, cursor + 4u, import_flags) ||
                !read_u16(image, cursor + 6u, library_version) ||
                !read_u16(image, cursor + 8u, stub_count) ||
                !read_u16(image, cursor + 10u, stub_size_words) ||
                !read_u32(image, cursor + 12u, nid_table) ||
                !read_u32(image, cursor + 16u, stub_text)) {
                status = PspStubScanStatus::MalformedStubEntry;
                break;
            }

            PspStubLibrary library;
            library.import_flags = import_flags;
            library.library_version = library_version;
            library.stub_count = stub_count;
            library.stub_size_words = stub_size_words;
            library.nid_table = nid_table;
            library.stub_text = stub_text;

            std::size_t name_file_offset = 0;
            if (!virtual_to_file(segments, name_address, name_file_offset)) {
                status = PspStubScanStatus::UnresolvedName;
            } else {
                library.name = read_name(image, name_file_offset);
            }

            const std::size_t entry_size =
                static_cast<std::size_t>(stub_size_words) * 4u;
            std::size_t entry = cursor + kStubHeaderSize;
            if (stub_count != 0u && entry_size < 8u) {
                status = PspStubScanStatus::MalformedStubEntry;
                break;
            }
            for (std::uint16_t s = 0; s < stub_count; ++s) {
                if (entry + 8u > limit) {
                    status = PspStubScanStatus::MalformedStubEntry;
                    break;
                }
                std::uint32_t first = 0;
                std::uint32_t second = 0;
                if (!read_u32(image, entry, first) || !read_u32(image, entry + 4u, second)) {
                    status = PspStubScanStatus::MalformedStubEntry;
                    break;
                }
                // The pair is (stub code address, NID) or (NID, stub code
                // address); the guest image decides which by what actually
                // points into a loaded segment. Never guess when both or
                // neither look addressable.
                PspStubImport import;
                if (address_is_loaded(segments, first) && !address_is_loaded(segments, second)) {
                    import.stub_address = first;
                    import.nid = second;
                } else if (address_is_loaded(segments, second) &&
                           !address_is_loaded(segments, first)) {
                    import.stub_address = second;
                    import.nid = first;
                } else {
                    status = PspStubScanStatus::MalformedStubEntry;
                    break;
                }
                library.imports.push_back(import);
                entry += entry_size;
            }

            if (!library.name.empty() || !library.imports.empty()) {
                libraries.push_back(std::move(library));
            }
            // Advance past this library header and all of its stub entries.
            cursor += kStubHeaderSize + static_cast<std::size_t>(stub_count) * entry_size;
        }
        if (status != PspStubScanStatus::Ok) break;
    }

    return status;
}

bool bind_import_stubs(
    PspMemory& memory,
    const std::vector<PspStubLibrary>& libraries,
    std::span<const PspImportBinding> bindings,
    std::uint32_t base_address,
    PspImportBindResult& result) {
    result = {};
    result.libraries = static_cast<std::uint32_t>(libraries.size());
    bool ok = true;
    for (const PspStubLibrary& library : libraries) {
        for (const PspStubImport& import : library.imports) {
            ++result.stubs;
            std::uint32_t service = kUnboundService;
            for (const PspImportBinding& binding : bindings) {
                if (binding.nid == import.nid) {
                    service = binding.service;
                    break;
                }
            }
            if (service == kUnboundService) {
                ++result.unresolved;
                result.missing_nids.push_back(import.nid);
            } else {
                ++result.resolved;
            }
            const std::uint32_t address = import.stub_address + base_address;
            if (!install_syscall_stub(memory, address, service)) ok = false;
        }
    }
    return ok;
}

PspElfLoadStatus load_module_with_imports(
    std::span<const std::uint8_t> image,
    PspMemory& memory,
    const PspElfModuleOptions& options,
    std::span<const PspImportBinding> bindings,
    PspElfModuleResult& result,
    PspImportBindResult& import_result) {
    import_result = {};
    std::vector<PspStubLibrary> libraries;
    const PspStubScanStatus scan = scan_import_stubs(image, libraries);
    if (scan != PspStubScanStatus::Ok) return PspElfLoadStatus::InvalidHeader;

    const PspElfLoader loader;
    const PspElfLoadStatus status =
        loader.load_module(image, memory, options, {}, result);
    if (status != PspElfLoadStatus::Ok) return status;

    // A failed bind leaves stubs pointing at nothing; report the address that
    // could not be written instead of handing back a module that faults later.
    if (!bind_import_stubs(memory, libraries, bindings, options.base_address, import_result)) {
        return PspElfLoadStatus::UnmappedSegment;
    }
    return PspElfLoadStatus::Ok;
}

} // namespace vr::psp
