#include "psp_elf_loader.h"

#include <cstdlib>
#include <iostream>
#include <vector>

using namespace vr::psp;

namespace {
int failures = 0;
void expect(bool condition, const char* message) {
    if (!condition) { std::cerr << "FAIL: " << message << '\n'; ++failures; }
}
void put16(std::vector<std::uint8_t>& data, std::size_t offset, std::uint16_t value) {
    data[offset] = static_cast<std::uint8_t>(value);
    data[offset + 1] = static_cast<std::uint8_t>(value >> 8u);
}
void put32(std::vector<std::uint8_t>& data, std::size_t offset, std::uint32_t value) {
    for (std::uint32_t i = 0; i < 4; ++i) data[offset + i] = static_cast<std::uint8_t>(value >> (i * 8u));
}
std::vector<std::uint8_t> make_elf() {
    std::vector<std::uint8_t> image(88, 0);
    image[0] = 0x7F; image[1] = 'E'; image[2] = 'L'; image[3] = 'F';
    image[4] = 1; image[5] = 1; image[6] = 1;
    put16(image, 16, 2);                  // ET_EXEC
    put16(image, 18, 8);                  // EM_MIPS
    put32(image, 20, 1);
    put32(image, 24, PspMemory::kRamBase);
    put32(image, 28, 52);
    put16(image, 40, 52);
    put16(image, 42, 32);
    put16(image, 44, 1);
    put32(image, 52, 1);                  // PT_LOAD
    put32(image, 56, 84);                 // p_offset
    put32(image, 60, PspMemory::kRamBase);// p_vaddr
    put32(image, 64, PspMemory::kRamBase);// p_paddr
    put32(image, 68, 4);                  // p_filesz
    put32(image, 72, 8);                  // p_memsz
    put32(image, 76, 5);                  // p_flags
    put32(image, 80, 4);                  // p_align
    image[84] = 0x21; image[85] = 0x43; image[86] = 0x65; image[87] = 0x87;
    return image;
}
}

int main() {
    PspElfLoader loader;
    PspMemory memory;
    PspElfLoadResult result{};
    auto image = make_elf();

    expect(loader.load(image, memory, result) == PspElfLoadStatus::Ok, "load valid ELF");
    expect(result.entry_point == PspMemory::kRamBase, "ELF entry point");
    expect(result.loaded_segments == 1 && result.loaded_bytes == 8, "ELF segment accounting");

    std::uint32_t word = 0;
    expect(memory.read_u32(PspMemory::kRamBase, word) && word == 0x87654321u,
           "ELF segment copied into PSP RAM");
    expect(memory.read_u32(PspMemory::kRamBase + 4u, word) && word == 0,
           "ELF BSS is zero initialized");

    auto non_executable = make_elf();
    put32(non_executable, 76, 4);
    expect(loader.load(non_executable, memory, result) == PspElfLoadStatus::EntryPointNotLoaded,
           "entry point must be inside executable segment");

    auto bad_machine = make_elf();
    put16(bad_machine, 18, 3);
    expect(loader.load(bad_machine, memory, result) == PspElfLoadStatus::UnsupportedMachine,
           "reject non-MIPS ELF");

    auto bad_segment = make_elf();
    put32(bad_segment, 60, 0x0A000000u);
    expect(loader.load(bad_segment, memory, result) == PspElfLoadStatus::UnmappedSegment,
           "reject unmapped load segment");

    auto truncated = make_elf();
    put32(truncated, 56, 0xFFFFFFF0u);
    expect(loader.load(truncated, memory, result) == PspElfLoadStatus::InvalidProgramHeader,
           "reject segment extending beyond file");

    if (failures != 0) {
        std::cerr << failures << " PSP ELF loader test(s) failed\n";
        return EXIT_FAILURE;
    }
    std::cout << "All PSP ELF loader tests passed\n";
    return EXIT_SUCCESS;
}
