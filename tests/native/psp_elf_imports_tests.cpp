#include "psp_elf_imports.h"
#include "psp_elf_loader.h"

#include <cstdint>
#include <cstring>
#include <iostream>
#include <string>
#include <vector>

namespace {

int failures = 0;

void expect(bool condition, const std::string& what) {
    if (!condition) {
        ++failures;
        std::cerr << "FAIL: " << what << std::endl;
    }
}

void put16(std::vector<std::uint8_t>& bytes, std::size_t offset, std::uint16_t value) {
    bytes[offset] = static_cast<std::uint8_t>(value & 0xFFu);
    bytes[offset + 1] = static_cast<std::uint8_t>((value >> 8u) & 0xFFu);
}

void put32(std::vector<std::uint8_t>& bytes, std::size_t offset, std::uint32_t value) {
    for (int i = 0; i < 4; ++i) {
        bytes[offset + i] = static_cast<std::uint8_t>((value >> (8u * i)) & 0xFFu);
    }
}

void put_name(std::vector<std::uint8_t>& bytes, std::size_t offset, const char* name) {
    std::strcpy(reinterpret_cast<char*>(bytes.data() + offset), name);
}

// Minimal ELF32 MIPS image: one PT_LOAD at 0x08800000, a .lib.stub section
// declaring one import library with two stubs, and a .shstrtab.
std::vector<std::uint8_t> build_image() {
    std::vector<std::uint8_t> bytes(0x1000, 0);

    bytes[0] = 0x7F; bytes[1] = 'E'; bytes[2] = 'L'; bytes[3] = 'F';
    bytes[4] = 1; bytes[5] = 1; bytes[6] = 1;
    put16(bytes, 16, 0xFFA0);        // e_type: PSP PRX
    put16(bytes, 18, 8);             // e_machine: MIPS
    put32(bytes, 20, 1);             // e_version
    put32(bytes, 24, 0x08800000);    // e_entry
    put32(bytes, 28, 52);            // e_phoff
    put32(bytes, 32, 84);            // e_shoff
    put16(bytes, 40, 52);            // e_ehsize
    put16(bytes, 42, 32);            // e_phentsize
    put16(bytes, 44, 1);             // e_phnum
    put16(bytes, 46, 40);            // e_shentsize
    put16(bytes, 48, 3);             // e_shnum
    put16(bytes, 50, 2);             // e_shstrndx

    put32(bytes, 52, 1);             // p_type: PT_LOAD
    put32(bytes, 56, 0);             // p_offset
    put32(bytes, 60, 0x08800000);    // p_vaddr
    put32(bytes, 68, 0x1000);        // p_filesz
    put32(bytes, 72, 0x1000);        // p_memsz

    // Section headers: null, .lib.stub, .shstrtab.
    put32(bytes, 84 + 40, 1);            // .lib.stub name offset
    put32(bytes, 84 + 80, 11);           // .shstrtab name offset
    put32(bytes, 84 + 40 + 16, 0x800);   // .lib.stub offset
    put32(bytes, 84 + 40 + 20, 36);      // .lib.stub size
    put32(bytes, 84 + 80 + 16, 0x900);   // .shstrtab offset
    put32(bytes, 84 + 80 + 20, 24);      // .shstrtab size

    put_name(bytes, 0x900, "");
    put_name(bytes, 0x901, ".lib.stub");
    put_name(bytes, 0x90B, ".shstrtab");

    // Stub section: 20-byte library header, then two 8-byte (address, NID) entries.
    put32(bytes, 0x800, 0x08800300);     // library name address
    put16(bytes, 0x804, 0x0001);         // import flags
    put16(bytes, 0x806, 0x0101);         // library version
    put16(bytes, 0x808, 2);              // number of stubs
    put16(bytes, 0x80A, 2);              // stub size in words
    put32(bytes, 0x80C, 0x08800400);     // NID table address
    put32(bytes, 0x810, 0x08800400);     // stub text address
    put32(bytes, 0x814, 0x08800400);     // entry 0: stub code address
    put32(bytes, 0x818, 0xA1B2C3D4u);    // entry 0: NID
    put32(bytes, 0x81C, 0x08800410);     // entry 1: stub code address
    put32(bytes, 0x820, 0x11223344u);    // entry 1: NID

    put_name(bytes, 0x300, "sceTest");
    return bytes;
}

} // namespace

int main() {
    const std::vector<std::uint8_t> image = build_image();

    std::vector<vr::psp::PspStubLibrary> libraries;
    const auto status = vr::psp::scan_import_stubs(image, libraries);
    expect(status == vr::psp::PspStubScanStatus::Ok, "stub section scans cleanly");
    expect(libraries.size() == 1, "one import library");
    if (!libraries.empty()) {
        expect(libraries[0].name == "sceTest", "library name resolves");
        expect(libraries[0].stub_count == 2, "stub count");
        expect(libraries[0].imports.size() == 2, "two imports");
        expect(libraries[0].imports[0].nid == 0xA1B2C3D4u, "first NID");
        expect(libraries[0].imports[0].stub_address == 0x08800400, "first stub address");
        expect(libraries[0].imports[1].nid == 0x11223344u, "second NID");
        expect(libraries[0].imports[1].stub_address == 0x08800410, "second stub address");
    }

    vr::psp::PspMemory memory;
    const std::vector<vr::psp::PspImportBinding> bindings{
        {0xA1B2C3D4u, 42u},
    };
    vr::psp::PspImportBindResult bound;
    const bool installed = vr::psp::bind_import_stubs(memory, libraries, bindings, 0u, bound);
    expect(installed, "stubs install");
    expect(bound.stubs == 2, "two stubs bound");
    expect(bound.resolved == 1, "one NID resolves");
    expect(bound.unresolved == 1, "one NID unresolved");
    expect(bound.missing_nids.size() == 1 && bound.missing_nids[0] == 0x11223344u,
           "missing NID recorded");

    std::uint32_t word = 0;
    expect(memory.read_u32(0x08800400, word) && word == (0x24020000u | 42u),
           "resolved stub is addiu v0, zero, service");
    expect(memory.read_u32(0x08800404, word) && word == 0x0000000Cu, "stub body is syscall");
    expect(memory.read_u32(0x08800410, word) && word == (0x24020000u | 0xFFFFu),
           "unresolved stub still lands on the unbound service");

    // Combined load + bind path.
    vr::psp::PspMemory loaded_memory;
    vr::psp::PspElfModuleOptions options;
    vr::psp::PspElfModuleResult module;
    vr::psp::PspImportBindResult combined;
    const auto load_status = vr::psp::load_module_with_imports(
        image, loaded_memory, options, bindings, module, combined);
    expect(load_status == vr::psp::PspElfLoadStatus::Ok, "module loads with imports");
    expect(module.entry_point == 0x08800000u, "entry point at linked address");
    expect(combined.stubs == 2, "combined path binds two stubs");
    expect(combined.resolved == 1 && combined.unresolved == 1, "combined counts");

    if (failures != 0) {
        std::cerr << failures << " failure(s)" << std::endl;
        return 1;
    }
    std::cout << "vr psp elf import tests passed" << std::endl;
    return 0;
}
