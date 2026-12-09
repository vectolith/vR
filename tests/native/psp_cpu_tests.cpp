#include "mips_cpu.h"

#include <cstdlib>
#include <iostream>
#include <vector>

using vr::psp::CpuFault;
using vr::psp::MipsCpu;
using vr::psp::PspMemory;

namespace {
int failures = 0;

void expect(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        ++failures;
    }
}

constexpr std::uint32_t i_type(std::uint32_t op, std::uint32_t rs, std::uint32_t rt, std::uint16_t imm) {
    return (op << 26u) | (rs << 21u) | (rt << 16u) | imm;
}

constexpr std::uint32_t r_type(std::uint32_t rs, std::uint32_t rt, std::uint32_t rd, std::uint32_t shamt, std::uint32_t funct) {
    return (rs << 21u) | (rt << 16u) | (rd << 11u) | (shamt << 6u) | funct;
}

void test_arithmetic_and_zero_register() {
    MipsCpu cpu(256);
    expect(cpu.load_words(0, {
        i_type(0x09, 0, 1, 12),          // addiu r1, zero, 12
        i_type(0x09, 1, 2, 30),          // addiu r2, r1, 30
        r_type(1, 2, 3, 0, 0x21),        // addu r3, r1, r2
        i_type(0x09, 0, 0, 99)           // attempt to write zero
    }), "load arithmetic program");

    for (int i = 0; i < 4; ++i) expect(cpu.step() == CpuFault::None, "arithmetic instruction executes");
    expect(cpu.reg(1) == 12, "ADDIU writes first register");
    expect(cpu.reg(2) == 42, "ADDIU sign-extended immediate");
    expect(cpu.reg(3) == 54, "ADDU result");
    expect(cpu.reg(0) == 0, "zero register remains immutable");
}

void test_branch_delay_slot() {
    MipsCpu cpu(256);
    expect(cpu.load_words(0, {
        i_type(0x09, 0, 1, 1),           // addiu r1, zero, 1
        i_type(0x04, 1, 1, 1),           // beq r1, r1, +1
        i_type(0x09, 0, 2, 7),           // delay slot: addiu r2, zero, 7
        i_type(0x09, 0, 3, 9)            // target: addiu r3, zero, 9
    }), "load branch program");

    expect(cpu.step() == CpuFault::None, "set branch condition");
    expect(cpu.step() == CpuFault::None, "execute branch");
    expect(cpu.pc() == 8, "branch delay slot is next instruction");
    expect(cpu.step() == CpuFault::None, "execute delay slot");
    expect(cpu.reg(2) == 7, "delay slot instruction commits");
    expect(cpu.pc() == 12, "branch target follows delay slot");
    expect(cpu.step() == CpuFault::None, "execute branch target");
    expect(cpu.reg(3) == 9, "branch target instruction commits");
}

void test_load_store() {
    MipsCpu cpu(256);
    expect(cpu.load_words(0, {
        i_type(0x09, 0, 1, 64),          // base address
        i_type(0x09, 0, 2, 1234),        // value
        i_type(0x2B, 1, 2, 0),           // sw r2, 0(r1)
        i_type(0x23, 1, 3, 0)            // lw r3, 0(r1)
    }), "load memory program");

    for (int i = 0; i < 4; ++i) expect(cpu.step() == CpuFault::None, "memory instruction executes");
    expect(cpu.reg(3) == 1234, "SW/LW round trip");
}

void test_alignment_fault() {
    MipsCpu cpu(256);
    expect(cpu.load_words(0, {
        i_type(0x09, 0, 1, 3),           // address 3
        i_type(0x23, 1, 2, 0)             // lw from unaligned address
    }), "load alignment program");
    expect(cpu.step() == CpuFault::None, "set unaligned address");
    expect(cpu.step() == CpuFault::MisalignedData, "misaligned word load faults");
}


void test_untaken_branch_still_has_delay_slot() {
    MipsCpu cpu(256);
    expect(cpu.load_words(0, {
        i_type(0x09, 0, 1, 1),           // addiu r1, zero, 1
        i_type(0x04, 1, 0, 1),           // beq r1, zero, +1 (not taken)
        i_type(0x09, 0, 2, 4),           // delay slot
        i_type(0x09, 0, 3, 5)            // fall-through
    }), "load untaken branch program");

    expect(cpu.step() == CpuFault::None, "prepare untaken branch");
    expect(cpu.step() == CpuFault::None, "execute untaken branch");
    expect(cpu.step() == CpuFault::None, "execute untaken branch delay slot");
    expect(cpu.reg(2) == 4 && cpu.pc() == 12, "untaken branch delay slot executes");
    expect(cpu.step() == CpuFault::None && cpu.reg(3) == 5, "untaken branch falls through");
}

void test_control_transfer_in_delay_slot() {
    MipsCpu cpu(256);
    expect(cpu.load_words(0, {
        i_type(0x04, 0, 0, 1),           // beq zero, zero, +1
        0x08000000u                      // j 0 in the delay slot
    }), "load nested control transfer program");

    expect(cpu.step() == CpuFault::None, "execute outer branch");
    expect(cpu.step() == CpuFault::ControlTransferInDelaySlot,
           "control transfer in a delay slot is rejected");
}


void test_multiply_divide_and_hi_lo() {
    MipsCpu cpu(256);
    cpu.set_reg(1, 0xFFFFFFF9u); // -7
    cpu.set_reg(2, 3u);
    expect(cpu.load_words(0, {
        r_type(1, 2, 0, 0, 0x18),        // mult r1, r2
        r_type(0, 0, 3, 0, 0x12),        // mflo r3
        r_type(0, 0, 4, 0, 0x10),        // mfhi r4
        r_type(1, 2, 0, 0, 0x1A),        // div r1, r2
        r_type(0, 0, 5, 0, 0x12),        // mflo r5
        r_type(0, 0, 6, 0, 0x10)         // mfhi r6
    }), "load multiply/divide program");

    for (int i = 0; i < 6; ++i) {
        expect(cpu.step() == CpuFault::None, "multiply/divide instruction executes");
    }
    expect(cpu.reg(3) == 0xFFFFFFEBu, "signed multiply low word");
    expect(cpu.reg(4) == 0xFFFFFFFFu, "signed multiply high word");
    expect(cpu.reg(5) == 0xFFFFFFFEu, "signed divide quotient");
    expect(cpu.reg(6) == 0xFFFFFFFFu, "signed divide remainder");
}

void test_unsigned_multiply() {
    MipsCpu cpu(256);
    cpu.set_reg(1, 0xFFFFFFFFu);
    cpu.set_reg(2, 2u);
    expect(cpu.load_words(0, {
        r_type(1, 2, 0, 0, 0x19),        // multu r1, r2
        r_type(0, 0, 3, 0, 0x12),        // mflo r3
        r_type(0, 0, 4, 0, 0x10)         // mfhi r4
    }), "load unsigned multiply program");
    for (int i = 0; i < 3; ++i) {
        expect(cpu.step() == CpuFault::None, "unsigned multiply instruction executes");
    }
    expect(cpu.reg(3) == 0xFFFFFFFEu, "unsigned multiply low word");
    expect(cpu.reg(4) == 1u, "unsigned multiply high word");
}


void test_regimm_branches_and_link() {
    MipsCpu cpu(256);
    expect(cpu.load_words(0, {
        i_type(0x09, 0, 1, 0xFFFF),       // addiu r1, zero, -1
        i_type(0x01, 1, 0x00, 1),         // bltz r1, +1
        i_type(0x09, 0, 2, 7),           // delay slot
        i_type(0x09, 0, 3, 9)            // target
    }), "load BLTZ program");
    expect(cpu.step() == CpuFault::None, "set negative branch operand");
    expect(cpu.step() == CpuFault::None, "execute BLTZ");
    expect(cpu.step() == CpuFault::None && cpu.reg(2) == 7, "BLTZ delay slot");
    expect(cpu.step() == CpuFault::None && cpu.reg(3) == 9, "BLTZ target");

    MipsCpu link_cpu(256);
    link_cpu.set_reg(1, 1);
    expect(link_cpu.load_words(0, {
        i_type(0x01, 1, 0x11, 1),         // bgezal r1, +1
        i_type(0x09, 0, 2, 3),
        i_type(0x09, 0, 3, 4)
    }), "load BGEZAL program");
    expect(link_cpu.step() == CpuFault::None, "execute BGEZAL");
    expect(link_cpu.reg(31) == 8, "BGEZAL writes return address");
    expect(link_cpu.step() == CpuFault::None, "execute BGEZAL delay slot");
    expect(link_cpu.step() == CpuFault::None && link_cpu.reg(3) == 4, "BGEZAL target");

    MipsCpu untaken_link_cpu(256);
    untaken_link_cpu.set_reg(1, 1);
    expect(untaken_link_cpu.load_words(0, {
        i_type(0x01, 1, 0x10, 1),         // bltzal r1, +1 (not taken)
        i_type(0x09, 0, 2, 3),
        i_type(0x09, 0, 3, 4)
    }), "load untaken BLTZAL program");
    expect(untaken_link_cpu.step() == CpuFault::None, "execute untaken BLTZAL");
    expect(untaken_link_cpu.reg(31) == 8, "branch-and-link writes RA when not taken");
    expect(untaken_link_cpu.step() == CpuFault::None, "execute untaken BLTZAL delay slot");
    expect(untaken_link_cpu.step() == CpuFault::None && untaken_link_cpu.reg(3) == 4,
           "untaken branch-and-link falls through");
}

void test_variable_shifts() {
    MipsCpu cpu(256);
    cpu.set_reg(1, 2);
    cpu.set_reg(2, 0x80000001u);
    expect(cpu.load_words(0, {
        r_type(1, 2, 3, 0, 0x04),         // sllv r3, r2, r1
        r_type(1, 2, 4, 0, 0x06),         // srlv r4, r2, r1
        r_type(1, 2, 5, 0, 0x07)          // srav r5, r2, r1
    }), "load variable shift program");
    for (int i = 0; i < 3; ++i) expect(cpu.step() == CpuFault::None, "variable shift executes");
    expect(cpu.reg(3) == 4u, "SLLV result");
    expect(cpu.reg(4) == 0x20000000u, "SRLV result");
    expect(cpu.reg(5) == 0xE0000000u, "SRAV result");
}


void test_cpu_executes_from_psp_memory_map() {
    PspMemory memory;
    MipsCpu cpu(memory);
    expect(cpu.load_words(PspMemory::kRamBase, {
        i_type(0x09, 0, 1, 42),          // addiu r1, zero, 42
        i_type(0x2B, 2, 1, 0),           // sw r1, 0(r2)
        i_type(0x23, 2, 3, 0)            // lw r3, 0(r2)
    }), "load code into PSP main RAM");
    cpu.reset(0x88000000u);              // cached alias of main RAM
    cpu.set_reg(2, PspMemory::kRamBase + 0x100u);
    for (int i = 0; i < 3; ++i) expect(cpu.step() == CpuFault::None, "execute from mapped PSP RAM");
    expect(cpu.reg(3) == 42u, "CPU load/store uses PSP memory bus");
    std::uint32_t value = 0;
    expect(memory.read_u32(0xA8000100u, value) && value == 42u,
           "CPU write visible through uncached RAM alias");
}


void test_signed_comparisons_and_loads() {
    MipsCpu cpu(256);
    cpu.set_reg(1, 0xFFFFFFFFu);
    cpu.set_reg(2, 1u);
    expect(cpu.write_u8(128u, 0x80u), "seed signed byte");
    expect(cpu.write_u16(130u, 0x8001u), "seed signed halfword");
    expect(cpu.load_words(0, {
        r_type(1, 2, 3, 0, 0x2A),        // slt r3, r1, r2
        r_type(1, 2, 4, 0, 0x2B),        // sltu r4, r1, r2
        i_type(0x20, 0, 5, 128),         // lb r5, 128(zero)
        i_type(0x24, 0, 6, 128),         // lbu r6, 128(zero)
        i_type(0x21, 0, 7, 130),         // lh r7, 130(zero)
        i_type(0x25, 0, 8, 130)          // lhu r8, 130(zero)
    }), "load signed operation program");

    for (int i = 0; i < 6; ++i)
        expect(cpu.step() == CpuFault::None, "signed operation executes");

    expect(cpu.reg(3) == 1u, "SLT compares signed 32-bit operands");
    expect(cpu.reg(4) == 0u, "SLTU compares unsigned 32-bit operands");
    expect(cpu.reg(5) == 0xFFFFFF80u, "LB sign extends byte");
    expect(cpu.reg(6) == 0x80u, "LBU zero extends byte");
    expect(cpu.reg(7) == 0xFFFF8001u, "LH sign extends halfword");
    expect(cpu.reg(8) == 0x8001u, "LHU zero extends halfword");
}

void test_signed_overflow() {
    MipsCpu cpu(256);
    cpu.set_reg(1, 0x7FFFFFFFu);
    expect(cpu.load_words(0, {i_type(0x08, 1, 2, 1)}), "load overflow program");
    expect(cpu.step() == CpuFault::ArithmeticOverflow, "ADDI reports signed overflow");
}
} // namespace

int main() {
    test_arithmetic_and_zero_register();
    test_branch_delay_slot();
    test_load_store();
    test_alignment_fault();
    test_signed_overflow();
    test_signed_comparisons_and_loads();
    test_multiply_divide_and_hi_lo();
    test_unsigned_multiply();
    test_regimm_branches_and_link();
    test_variable_shifts();
    test_cpu_executes_from_psp_memory_map();
    test_untaken_branch_still_has_delay_slot();
    test_control_transfer_in_delay_slot();

    if (failures != 0) {
        std::cerr << failures << " test(s) failed\n";
        return EXIT_FAILURE;
    }
    std::cout << "All PSP MIPS CPU tests passed\n";
    return EXIT_SUCCESS;
}
