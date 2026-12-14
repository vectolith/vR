#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "../memory/psp_memory.h"
#include "psp_elf_loader.h"

namespace vr::psp {

// One import listed by a .lib.stub library: the NID the guest was linked
// against and the stub code address the guest calls through.
struct PspStubImport {
    std::uint32_t nid{0};
    std::uint32_t stub_address{0};
};

// One import library described by a .lib.stub section entry. Field meanings
// follow the PSP module layout (yapspd 26.2.2.6).
struct PspStubLibrary {
    std::string name;
    std::uint16_t import_flags{0};
    std::uint16_t library_version{0};
    std::uint16_t stub_count{0};
    std::uint16_t stub_size_words{0};
    std::uint32_t nid_table{0};
    std::uint32_t stub_text{0};
    std::vector<PspStubImport> imports;
};

enum class PspStubScanStatus : std::uint8_t {
    Ok,
    NoSectionTable,
    MalformedStubEntry,
    UnresolvedName
};

// Scans every .lib.stub section of an ELF/PRX image and returns the import
// libraries it declares. Names are resolved through the image's own PT_LOAD
// segments. Returns Ok with an empty list when the image imports nothing.
[[nodiscard]] PspStubScanStatus scan_import_stubs(
    std::span<const std::uint8_t> image,
    std::vector<PspStubLibrary>& libraries);

// NID to HLE service binding: the service index vR's kernel implements for
// this NID.
struct PspImportBinding {
    std::uint32_t nid{0};
    std::uint32_t service{0};
};

struct PspImportBindResult {
    std::uint32_t libraries{0};
    std::uint32_t stubs{0};
    std::uint32_t resolved{0};
    std::uint32_t unresolved{0};
    // NIDs the binding table did not cover, in encounter order. Unresolved
    // stubs still get code, so a guest that calls one faults on a documented
    // unimplemented service instead of jumping into whatever was in memory.
    std::vector<std::uint32_t> missing_nids;
};

// Service index used for a stub whose NID has no binding.
static constexpr std::uint32_t kUnboundService = 0xFFFFu;

// Installs syscall stubs for every scanned import whose NID appears in
// bindings, and an unbound stub for the rest. base_address is added to each
// stub address for rebased modules.
[[nodiscard]] bool bind_import_stubs(
    PspMemory& memory,
    const std::vector<PspStubLibrary>& libraries,
    std::span<const PspImportBinding> bindings,
    std::uint32_t base_address,
    PspImportBindResult& result);

// Loads a module and resolves its imports in one step: PT_LOAD placement,
// relocations, .lib.stub scan, then NID binding. Returns the loader status;
// binding counts land in import_result.
[[nodiscard]] PspElfLoadStatus load_module_with_imports(
    std::span<const std::uint8_t> image,
    PspMemory& memory,
    const PspElfModuleOptions& options,
    std::span<const PspImportBinding> bindings,
    PspElfModuleResult& result,
    PspImportBindResult& import_result);

    // Loads a module and binds its imports through the built-in NID registry, which
    // is the path every real guest takes: a NID in the registry runs its HLE service,
    // and one that is not there installs an unbound stub that faults on call.
    [[nodiscard]] PspElfLoadStatus load_module_with_default_bindings(
        std::span<const std::uint8_t> image,
        PspMemory& memory,
        const PspElfModuleOptions& options,
        PspElfModuleResult& result,
        PspImportBindResult& import_result);

} // namespace vr::psp
