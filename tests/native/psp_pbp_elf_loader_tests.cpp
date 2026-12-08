#include "mips_cpu.h"
#include "psp_pbp_elf_loader.h"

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
    for (std::uint32_t i = 0; i < 4; ++i)
        data[offset + i] = static_cast<std::uint8_t>(value >> (i * 8u));
}
std::vector<std::uint8_t> make_elf() {
    std::vector<std::uint8_t> image(88, 0);
    image[0] = 0x7F; image[1] = 'E'; image[2] = 'L'; image[3] = 'F';
    image[4] = 1; image[5] = 1; image[6] = 1;
    put16(image, 16, 2); put16(image, 18, 8); put32(image, 20, 1);
    put32(image, 24, PspMemory::kRamBase); put32(image, 28, 52);
    put16(image, 40, 52); put16(image, 42, 32); put16(image, 44, 1);
    put32(image, 52, 1); put32(image, 56, 84);
    put32(image, 60, PspMemory::kRamBase); put32(image, 64, PspMemory::kRamBase);
    put32(image, 68, 4); put32(image, 72, 4); put32(image, 76, 5); put32(image, 80, 4);
    put32(image, 84, 0x2401002Au); // addiu $at, $zero, 42
    return image;
}
std::vector<std::uint8_t> make_pbp() {
    const auto elf = make_elf();
    std::vector<std::uint8_t> pbp(40 + elf.size(), 0);
    pbp[1] = 'P'; pbp[2] = 'B'; pbp[3] = 'P';
    put32(pbp, 4, 0x00010000u);
    for (std::size_t i = 0; i < 6; ++i) put32(pbp, 8 + i * 4, 40u);
    put32(pbp, 8 + 6 * 4, 40u);
    put32(pbp, 8 + 7 * 4, static_cast<std::uint32_t>(pbp.size()));
    for (std::size_t i = 0; i < elf.size(); ++i) pbp[40 + i] = elf[i];
    return pbp;
}
}

int main() {
    PspPbpElfLoader loader;
    PspMemory memory;
    PspElfLoadResult result{};
    auto pbp = make_pbp();
    expect(loader.load(pbp, memory, result) == PspPbpElfLoadStatus::Ok,
           "load raw ELF from PBP DATA.PSP");
    expect(result.entry_point == PspMemory::kRamBase, "preserve ELF entry point");

    MipsCpu cpu(memory);
    cpu.reset(result.entry_point);
    expect(cpu.step() == CpuFault::None, "execute PBP embedded ELF entry instruction");
    expect(cpu.reg(1) == 42u, "embedded homebrew ELF executes through PSP CPU");

    auto invalid = pbp;
    invalid[1] = 'X';
    expect(loader.load(invalid, memory, result) == PspPbpElfLoadStatus::InvalidPbp,
           "reject invalid PBP container");

    std::vector<std::uint8_t> empty_pbp(40, 0);
    empty_pbp[1] = 'P'; empty_pbp[2] = 'B'; empty_pbp[3] = 'P';
    put32(empty_pbp, 8, 40u);
    for (std::size_t i = 1; i < 8; ++i) put32(empty_pbp, 8 + i * 4, 40u);
    expect(loader.load(empty_pbp, memory, result) == PspPbpElfLoadStatus::MissingExecutable,
           "reject PBP without DATA.PSP payload");

    if (failures != 0) {
        std::cerr << failures << " PBP ELF loader test(s) failed\n";
        return EXIT_FAILURE;
    }
    std::cout << "All PBP ELF loader tests passed\n";
    return EXIT_SUCCESS;
}
