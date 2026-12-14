// The VFPU file is per-thread on the Allegrex. A thread switch through an HLE call
// has to carry the 128 registers, the control file, the condition flag and any
// pending prefix across, or two threads using vectors corrupt each other. This test
// makes both threads touch S0 with different values and makes one of them leave a
// pending source prefix behind before switching away.
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <iostream>
#include <string>
#include <vector>

#include "mips_cpu.h"
#include "psp_kernel.h"
#include "psp_memory.h"

namespace {

int failures = 0;

void expect(bool condition, const std::string& name) {
    if (!condition) {
        ++failures;
        std::cerr << "FAIL: " << name << "\n";
    }
}

std::uint32_t lui(int rt, std::uint32_t address) {
    return 0x3C000000u | (static_cast<std::uint32_t>(rt) << 16) | ((address >> 16u) & 0xFFFFu);
}
std::uint32_t ori(int rt, int rs, std::uint32_t immediate) {
    return 0x34000000u | (static_cast<std::uint32_t>(rs) << 21) | (static_cast<std::uint32_t>(rt) << 16) |
           (immediate & 0xFFFFu);
}
std::uint32_t addiu(int rt, int rs, std::int16_t immediate) {
    return 0x24000000u | (static_cast<std::uint32_t>(rs) << 21) | (static_cast<std::uint32_t>(rt) << 16) |
           static_cast<std::uint16_t>(immediate);
}
std::uint32_t addu(int rd, int rs, int rt) {
    return (static_cast<std::uint32_t>(rs) << 21) | (static_cast<std::uint32_t>(rt) << 16) |
           (static_cast<std::uint32_t>(rd) << 11) | 0x21u;
}
std::uint32_t syscall() { return 0x0000000Cu; }
std::uint32_t nop() { return 0x00000000u; }

// vcst.q vd, <constant index>
std::uint32_t vcst_q(int vd, int constant) {
    // vcst lives in the five-bit subopcode slot 3: bits 21..25 carry 00011.
    return 0xD0600000u | (static_cast<std::uint32_t>(constant & 0x1F) << 16) |
           (static_cast<std::uint32_t>(vd & 0x7F)) | 0x8080u;
}
// vone.q vd
std::uint32_t vone_q(int vd) {
    return 0xD0070000u | (static_cast<std::uint32_t>(vd & 0x7F)) | 0x8080u;
}
// vmov.q vd, vs
std::uint32_t vmov_q(int vd, int vs) {
    return 0xD0000000u | (static_cast<std::uint32_t>(vs & 0x7F) << 8) |
           (static_cast<std::uint32_t>(vd & 0x7F)) | 0x8080u;
    // Bits 8..14 carry v s, bit 15 and bit 7 carry the quad size.
}
// vpfxs: negate lane 0 (bit 3 of the first five-bit lane field).
std::uint32_t vpfxs_negate_lane0() { return 0xDC000008u; }
// sv.q vt, offset(base)
std::uint32_t sv_q(int vt, int base, std::int16_t offset) {
    return 0xF8000000u | (static_cast<std::uint32_t>(base) << 21) | ((static_cast<std::uint32_t>(vt) >> 5) & 1u) |
           (static_cast<std::uint32_t>(vt & 0x1F) << 16) |
           (static_cast<std::uint32_t>(offset) & 0xFFFCu);
}

} // namespace

int main() {
    vr::psp::PspMemory memory;
    vr::psp::Cop0 cop0{};
    vr::psp::MipsCpu cpu(memory);
    vr::psp::PspKernel kernel(memory, cop0);
    cpu.attach_kernel(&kernel);
    kernel.reset();

    constexpr std::uint32_t main_entry = 0x08801000u;
    constexpr std::uint32_t worker_entry = 0x08802000u;
    constexpr std::uint32_t name_slot = 0x08805000u;
    constexpr std::uint32_t slot_main = 0x08805100u;
    constexpr std::uint32_t slot_worker = 0x08805200u;
    constexpr std::uint32_t slot_prefix = 0x08805300u;
    constexpr std::uint32_t slot_one = 0x08805400u;

    // An empty thread name, so the kernel allocates the table entry itself.
    expect(memory.write_u8(name_slot, 0u), "write empty thread name");

    const std::vector<std::uint32_t> main_program = {
        vcst_q(0, 1),           // S0 = 1.0 in the main thread
        vpfxs_negate_lane0(),   // a source prefix that is still pending at the switch
        lui(4, name_slot),      // a0 = thread name
        ori(4, 4, name_slot),
        lui(5, worker_entry),   // a1 = entry
        ori(5, 5, worker_entry),
        addiu(6, 0, 0x10),      // a2 = priority 16, outranks main
        addiu(7, 0, 0x400),     // a3 = stack size
        ori(2, 0, 6),           // v0 = CreateThread
        syscall(),
        addu(16, 2, 0),         // s0 = uid
        addu(4, 16, 0),         // a0 = uid
        ori(2, 0, 7),           // v0 = StartThread
        syscall(),              // preempts into the worker
        lui(8, slot_main),      // t0 = slot
        ori(8, 8, slot_main),
        sv_q(0, 8, 0),          // store S0
        ori(2, 0, 4),           // v0 = ExitThread
        syscall(),
        nop(),
    };

    const std::vector<std::uint32_t> worker_program = {
        vcst_q(0, 2),           // S0 = 2.0 in the worker
        vone_q(4),              // S4 = 1.0
        lui(10, slot_one),      // capture S4 straight after vone
        ori(10, 10, slot_one),
        sv_q(4, 10, 0),
        vmov_q(8, 4),           // S8 = S4, unless a leaked prefix negates lane 0
        lui(8, slot_worker),
        ori(8, 8, slot_worker),
        sv_q(0, 8, 0),          // store the worker's S0
        lui(9, slot_prefix),
        ori(9, 9, slot_prefix),
        sv_q(8, 9, 0),          // store S8
        ori(2, 0, 4),           // v0 = ExitThread
        syscall(),
        nop(),
    };

    expect(cpu.load_words(main_entry, main_program), "load the main program");
    expect(cpu.load_words(worker_entry, worker_program), "load the worker program");

    const std::uint32_t main_thread = kernel.create_thread("main", main_entry, 0u, 0x20, 0x1000u);
    expect(main_thread != 0, "create the main thread");
    expect(kernel.start_thread(main_thread), "start the main thread");
    cpu.reset(main_entry);

    int steps = 0;
    vr::psp::CpuFault fault = vr::psp::CpuFault::None;
    while (kernel.current_thread() != nullptr && steps < 256) {
        fault = cpu.step();
        if (fault != vr::psp::CpuFault::None) break;
        ++steps;
    }

    expect(fault == vr::psp::CpuFault::None, "the guest ran without a CPU fault");
    expect(kernel.current_thread() == nullptr, "every thread finished");

    std::uint32_t main_bits = 0;
    std::uint32_t worker_bits = 0;
    std::uint32_t prefix_bits = 0;
    std::uint32_t one_bits = 0;
    expect(cpu.read_u32(slot_main, main_bits), "read the main slot");
    expect(cpu.read_u32(slot_worker, worker_bits), "read the worker slot");
    expect(cpu.read_u32(slot_prefix, prefix_bits), "read the prefix slot");
    expect(cpu.read_u32(slot_one, one_bits), "read the one slot");

    std::printf("slots: main=%08x worker=%08x prefix=%08x threads=%zu\n", main_bits, worker_bits,
                prefix_bits, static_cast<std::size_t>(kernel.thread_count()));

    const std::uint32_t one = 0x3F800000u;
    const std::uint32_t two = 0x40000000u;
    expect(worker_bits == two, "the worker saw its own S0 of 2.0");
    expect(main_bits == one, "the main thread's S0 survived the switch as 1.0");
    expect(one_bits == one, "vone wrote 1.0 in the worker");
    expect(prefix_bits == one, "the main thread's pending prefix did not reach the worker");

    if (failures == 0) {
        std::printf("psp_vfpu_thread_tests: ok\n");
        return 0;
    }
    std::cerr << "psp_vfpu_thread_tests: " << failures << " failure(s)\n";
    return 1;
}
