#pragma once

#include "../memory/psp_memory.h"
#include "psp_elf_relocations.h"

#include <cstdint>
#include <span>
#include <vector>

namespace vr::psp {

enum class PspElfLoadStatus : std::uint8_t {
    Ok,
    InvalidArgument,
    InvalidHeader,
    UnsupportedMachine,
    InvalidProgramHeader,
    UnmappedSegment,
    EntryPointNotLoaded,
    InvalidDynamicSection
};

struct PspElfLoadResult {
    std::uint32_t entry_point{0};
    std::uint32_t loaded_segments{0};
    std::uint64_t loaded_bytes{0};
};

// One import stub to plant: a guest-visible address that the image calls
// through, and the HLE service index the stub must land on.
struct PspImportStub {
    std::uint32_t address{0};
    std::uint32_t service{0};
};

struct PspElfModuleOptions {
    // Added to every PT_LOAD address and to the entry point. Zero loads the
    // image at its linked addresses.
    std::uint32_t base_address{0};
    bool apply_relocations{true};
    bool install_stubs{true};
};

struct PspElfModuleResult {
    std::uint32_t entry_point{0};
    std::uint32_t base_address{0};
    std::uint32_t loaded_segments{0};
    std::uint64_t loaded_bytes{0};
    PspRelocationResult relocations{};
    std::uint32_t stubs_installed{0};
    std::uint32_t dynamic_relocations{0};
};

class PspElfLoader {
public:
    // Loads ELF32 little-endian MIPS PT_LOAD segments only, at their linked
    // addresses, with no relocation processing.
    [[nodiscard]] PspElfLoadStatus load(
        std::span<const std::uint8_t> image,
        PspMemory& memory,
        PspElfLoadResult& result) const;

    // Loads a PSP executable or PRX the way the system loader does: optional
    // rebasing, PT_LOAD placement, dynamic relocation application (DT_REL and
    // DT_RELA), and import stub installation. Returns Ok only when every
    // segment, dynamic table entry and stub landed.
    [[nodiscard]] PspElfLoadStatus load_module(
        std::span<const std::uint8_t> image,
        PspMemory& memory,
        const PspElfModuleOptions& options,
        std::span<const PspImportStub> stubs,
        PspElfModuleResult& result) const;
};

// Writes the 16-byte Allegrex syscall stub at address:
//   addiu $v0, $zero, service ; syscall ; jr $ra ; nop
[[nodiscard]] bool install_syscall_stub(
    PspMemory& memory, std::uint32_t address, std::uint32_t service);

} // namespace vr::psp
