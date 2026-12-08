#include "psp_memory.h"

#include <cstdlib>
#include <iostream>

using vr::psp::PspMemory;

namespace {
int failures = 0;
void expect(bool condition, const char* message) {
    if (!condition) { std::cerr << "FAIL: " << message << '\n'; ++failures; }
}
}

int main() {
    PspMemory memory;
    std::uint32_t word = 0;
    std::uint16_t half = 0;

    expect(memory.write_u32(PspMemory::kRamBase, 0x12345678u), "write RAM base");
    expect(memory.read_u32(0x88000000u, word) && word == 0x12345678u,
           "cached KSEG0 alias sees RAM");
    expect(memory.read_u32(0xA8000000u, word) && word == 0x12345678u,
           "uncached KSEG1 alias sees RAM");

    expect(memory.write_u16(PspMemory::kVramBase, 0xABCDu), "write VRAM");
    expect(memory.read_u16(0x84000000u, half) && half == 0xABCDu,
           "cached VRAM alias sees data");
    expect(memory.read_u16(0xA4000000u, half) && half == 0xABCDu,
           "uncached VRAM alias sees data");

    expect(memory.write_u8(PspMemory::kScratchpadBase, 0x5Au), "write scratchpad");
    std::uint8_t byte = 0;
    expect(memory.read_u8(0x80010000u, byte) && byte == 0x5Au,
           "scratchpad KSEG0 alias sees data");

    expect(!memory.read_u32(PspMemory::kRamBase + 1u, word), "unaligned word read rejected");
    expect(!memory.write_u16(PspMemory::kRamBase + 1u, 0), "unaligned halfword write rejected");
    expect(!memory.contains(0x0A000000u), "unmapped address rejected");
    expect(!memory.contains(PspMemory::kRamBase + static_cast<std::uint32_t>(PspMemory::kRamSize), 4),
           "RAM end is exclusive");
    expect(memory.contains(PspMemory::kRamBase + static_cast<std::uint32_t>(PspMemory::kRamSize) - 4u, 4),
           "last RAM word is mapped");

    if (failures != 0) {
        std::cerr << failures << " PSP memory test(s) failed\n";
        return EXIT_FAILURE;
    }
    std::cout << "All PSP memory map tests passed\n";
    return EXIT_SUCCESS;
}
