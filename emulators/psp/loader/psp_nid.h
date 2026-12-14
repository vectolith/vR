#pragma once

#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

#include "psp_elf_imports.h"

namespace vr::psp {

// Sony's NID for an imported symbol is the first four bytes of the SHA-1 of the
// symbol name, read little-endian. This is the hash the SDK generates for the
// .lib.stub tables, so the resolver reproduces it rather than carrying a table of
// magic numbers: a name in the registry below is enough to bind.
[[nodiscard]] std::uint32_t psp_nid(std::string_view symbol_name);

// One import library entry: the library a symbol belongs to, its name, and the
// vR service the kernel runs for it.
struct PspNidEntry {
    std::string_view library;
    std::string_view function;
    std::uint32_t service;
};

// Every Sony import vR binds today. Adding support for a call means adding a row
// here, not a hand-computed constant.
[[nodiscard]] std::span<const PspNidEntry> psp_nid_registry();

// The same registry in the form the loader consumes, with each NID hashed once
// on first use.
[[nodiscard]] std::span<const PspImportBinding> psp_default_import_bindings();

// Name and library for a NID, for error reporting when a guest calls something
// unimplemented. Returns nullptr when the NID is not in the registry.
[[nodiscard]] const PspNidEntry* psp_nid_lookup(std::uint32_t nid);

} // namespace vr::psp
