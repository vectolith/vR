#include "psp_elf_loader.h"
#include "psp_elf_relocations.h"

#include "mips_cpu.h"
#include "psp_kernel.h"

#include <array>
#include <cstdlib>
#include <iostream>
#include <span>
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

// Two loadable segments: code at kRamBase and data at kRamBase + 0x1000.
constexpr std::uint32_t kDataBase = PspMemory::kRamBase + 0x1000u;

std::vector<std::uint8_t> make_elf() {
    std::vector<std::uint8_t> image(152, 0);
    image[0] = 0x7F; image[1] = 'E'; image[2] = 'L'; image[3] = 'F';
    image[4] = 1; image[5] = 1; image[6] = 1;
    put16(image, 16, 0xFFA0);              // Sony PRX type
    put16(image, 18, 8);                   // EM_MIPS
    put32(image, 20, 1);
    put32(image, 24, PspMemory::kRamBase);
    put32(image, 28, 52);
    put16(image, 40, 52);
    put16(image, 42, 32);
    put16(image, 44, 2);
    // Segment 0.
    put32(image, 52, 1);                   // PT_LOAD
    put32(image, 56, 116);                 // p_offset
    put32(image, 60, PspMemory::kRamBase); // p_vaddr
    put32(image, 64, PspMemory::kRamBase);
    put32(image, 68, 16);                  // p_filesz
    put32(image, 72, 0x40);                // p_memsz
    put32(image, 76, 5);                   // executable
    put32(image, 80, 4);
    // Segment 1.
    put32(image, 84, 1);
    put32(image, 88, 132);
    put32(image, 92, kDataBase);
    put32(image, 96, kDataBase);
    put32(image, 100, 4);
    put32(image, 104, 0x20);
    put32(image, 108, 6);
    put32(image, 112, 4);
    for (std::uint32_t i = 0; i < 16; ++i) image[116 + i] = 0;
    put32(image, 116, 0x08000000u);        // jal 0
    put32(image, 132, 0x11111111u);
    return image;
}

std::uint32_t info(std::uint32_t type, std::uint32_t readwrite, std::uint32_t relative = 0) {
    return type | (readwrite << 8u) | (relative << 16u);
}
} // namespace

int main() {
    // --- Relocation semantics ------------------------------------------------
    {
        PspMemory memory;
        PspSegmentBases bases;
        bases.vaddr[0] = PspMemory::kRamBase;
        bases.loaded[0] = true;
        bases.vaddr[1] = kDataBase;
        bases.loaded[1] = true;

        const std::array<std::uint32_t, 8> words = {
            0x00000000u,   // R_MIPS_32 against segment 1
            0x08000000u,   // R_MIPS_26 against segment 1
            0x3C010000u,   // HI16 of a lui
            0x24810000u,   // LO16 partner
            0x3C020000u,   // HI16 with no LO16 partner
            0x00000000u,
            0x00000000u,
            0x00000000u,
        };
        for (std::size_t i = 0; i < words.size(); ++i) {
            expect(memory.write_u32(PspMemory::kRamBase + i * 4u, words[i]), "seed relocation words");
        }

        const std::vector<PspRelocationEntry> relocations = {
            {0x00, info(2, 0, 1)},  // R_MIPS_32
            {0x04, info(3, 0, 1)},  // R_MIPS_26
            {0x08, info(4, 0, 1)},  // R_MIPS_HI16
            {0x0C, info(5, 0, 1)},  // R_MIPS_LO16
            {0x10, info(4, 0, 1)},  // unpaired HI16
        };

        const auto result = apply_relocations(bases, relocations, memory);
        expect(result.applied == 4u, "four relocations applied");
        expect(result.unpaired_hi16 == 1u, "unpaired HI16 reported, not applied");
        expect(result.skipped == 0u && result.unknown_type == 0u, "no skipped relocations");

        std::uint32_t word = 0;
        expect(memory.read_u32(PspMemory::kRamBase, word) && word == kDataBase,
               "R_MIPS_32 adds the segment base");
        expect(memory.read_u32(PspMemory::kRamBase + 4u, word) &&
                   word == (0x08000000u | ((kDataBase >> 2u) & 0x03FFFFFFu)),
               "R_MIPS_26 rebases the jump target");
        // The lui/addiu pair resolves to the data base: kDataBase high half, 0x1000 low.
        expect(memory.read_u32(PspMemory::kRamBase + 8u, word) &&
                   (word & 0xFFFFu) == ((kDataBase + 0x8000u) >> 16u),
               "R_MIPS_HI16 resolves the high half of the addend");
        expect(memory.read_u32(PspMemory::kRamBase + 0x0Cu, word) && (word & 0xFFFFu) == 0x1000u,
               "R_MIPS_LO16 adds the segment base");
        expect(memory.read_u32(PspMemory::kRamBase + 0x10u, word) && word == 0x3C020000u,
               "unpaired HI16 instruction is left untouched");
    }

    // --- Module load: rebasing and stub installation --------------------------
    {
        PspMemory memory;
        PspElfLoader loader;
        PspElfModuleOptions options;
        options.base_address = 0x1000u;
        PspElfModuleResult result;

        std::array<PspImportStub, 1> stubs = {{PspMemory::kRamBase + 0x200u, 0x77u}};
        auto image = make_elf();
        expect(loader.load_module(image, memory, options, stubs, result) == PspElfLoadStatus::Ok,
               "load PRX module with rebasing");
        expect(result.base_address == 0x1000u, "module base reported");
        expect(result.entry_point == PspMemory::kRamBase + 0x1000u, "entry point rebased");
        expect(result.stubs_installed == 1u, "one import stub installed");

        std::uint32_t word = 0;
        expect(memory.read_u32(PspMemory::kRamBase + 0x1000u, word) && word == 0x08000000u,
               "code segment landed at the rebased address");
        expect(memory.read_u32(PspMemory::kRamBase + 0x200u, word) && word == 0x24020077u,
               "stub sets v0 to the service index");
        expect(memory.read_u32(PspMemory::kRamBase + 0x204u, word) && word == 0x0000000Cu,
               "stub issues syscall");
        expect(memory.read_u32(PspMemory::kRamBase + 0x208u, word) && word == 0x03E00008u,
               "stub returns to the caller");
        expect(memory.read_u32(PspMemory::kRamBase + 0x20Cu, word) && word == 0u,
               "stub padding is nop");
    }

    // --- A stub actually reaches the HLE kernel when executed ----------------
    {
        PspMemory memory;
        MipsCpu cpu(memory);
        PspKernel kernel(memory, cpu.cop0());
        cpu.attach_kernel(&kernel);
        expect(install_syscall_stub(memory, PspMemory::kRamBase + 0x400u, 0x0FFu),
               "install executable stub");

        cpu.reset(PspMemory::kRamBase + 0x400u);
        expect(cpu.step() == CpuFault::None, "stub addiu executes");
        expect(cpu.reg(2u) == 0x0FFu, "stub loaded the service index into v0");
        expect(cpu.step() == CpuFault::None, "stub syscall executes");
        expect(kernel.unimplemented_syscalls() == 1u,
               "unknown service counted by the kernel, not silently ignored");
    }

    // --- Existing whole-image behaviour still holds --------------------------
    {
        PspMemory memory;
        PspElfLoader loader;
        PspElfLoadResult result{};
        auto image = make_elf();
        put32(image, 72, 0x40);
        expect(loader.load(image, memory, result) == PspElfLoadStatus::Ok, "plain load still works");
        expect(result.loaded_segments == 2u, "both segments loaded");
        std::uint32_t word = 0;
        expect(memory.read_u32(kDataBase, word) && word == 0x11111111u, "data segment copied");
    }

    if (failures != 0) {
        std::cerr << failures << " PSP ELF loader test(s) failed\n";
        return EXIT_FAILURE;
    }
    std::cout << "All PSP ELF loader tests passed\n";
    return EXIT_SUCCESS;
}
