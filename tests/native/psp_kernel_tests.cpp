#include <array>
#include "test_store.h"
#include <cmath>
#include <cstdint>
#include <iostream>
#include <string>

#include "mips_cpu.h"
#include "psp_cop0.h"
#include "psp_kernel.h"
#include "psp_memory.h"
#include "psp_timer.h"
#include "psp_vfpu.h"

namespace {

int failures = 0;

void expect(bool condition, const std::string& name) {
    if (!condition) {
        ++failures;
        std::cerr << "FAIL: " << name << "\n";
    }
}

bool near(float a, float b, float tolerance = 1e-5f) { return std::fabs(a - b) <= tolerance; }

} // namespace

int main() {
    // ---- VFPU arithmetic, matrices, conversions -----------------------------
    {
        vr::psp::Vfpu vfpu;
        vfpu.reset();
        vfpu.set_s(0, 1.0f); vfpu.set_s(1, 2.0f); vfpu.set_s(2, 3.0f); vfpu.set_s(3, 4.0f);
        vfpu.set_s(4, 10.0f); vfpu.set_s(5, 20.0f); vfpu.set_s(6, 30.0f); vfpu.set_s(7, 40.0f);
        vfpu.add(8, 0, 4);
        expect(near(vfpu.s(8), 11.0f) && near(vfpu.s(11), 44.0f), "vadd");
        vfpu.sub(12, 4, 0);
        expect(near(vfpu.s(12), 9.0f), "vsub");
        vfpu.mul(16, 0, 4);
        expect(near(vfpu.s(19), 160.0f), "vmul");
        vfpu.div(20, 4, 0);
        expect(near(vfpu.s(20), 10.0f), "vdiv");
        expect(near(vfpu.dot(0, 4), 1.0f * 10.0f + 2.0f * 20.0f + 3.0f * 30.0f), "vdot3");
        expect(near(vfpu.homogeneous_dot(0, 4), 1.0f * 10.0f + 2.0f * 20.0f + 3.0f * 30.0f + 4.0f * 40.0f), "vhdp");
        vfpu.sqrt(24, 0);
        expect(near(vfpu.s(24), 1.0f), "vsqrt");
        vfpu.rcp(28, 1);
        expect(near(vfpu.s(28), 0.5f), "vrcp");

        // 4x4 matrix multiply: identity * A == A
        vfpu.matrix_identity(0);
        for (int i = 0; i < 16; ++i) vfpu.set_s(16 + i, static_cast<float>(i + 1));
        vfpu.matrix_multiply(2, 0, 1);
        expect(near(vfpu.s(32), 1.0f) && near(vfpu.s(47), 16.0f), "vmmul identity");
        vfpu.matrix_zero(3);
        expect(near(vfpu.s(48), 0.0f), "vmzero");

        // float <-> int conversions round trip through the bit view
        vfpu.set_s(4, 7.6f);
        vfpu.float_to_integer(8, 4);
        expect(vfpu.bits(8) == 8u, "vf2i rounds");
        vfpu.set_s(4, -3.9f);
        vfpu.float_to_integer_truncate(8, 4);
        expect(vfpu.bits(8) == static_cast<std::uint32_t>(static_cast<std::int32_t>(-3)), "vf2iz truncates");
        vfpu.set_bits(4, static_cast<std::uint32_t>(static_cast<std::int32_t>(-5)));
        vfpu.integer_to_float(8, 4);
        expect(near(vfpu.s(8), -5.0f), "vi2f");
    }

    // ---- COP0 exception state ----------------------------------------------
    {
        vr::psp::Cop0 cop0;
        cop0.reset();
        cop0.set_status(0x00000001u); // IE set
        cop0.set_intc_enable(vr::psp::kInterruptTimer0);
        cop0.raise_line(vr::psp::kInterruptTimer0);
        expect(cop0.interrupts_enabled(), "interrupt enabled when pending line is unmasked");
        const std::uint32_t vector = cop0.raise(vr::psp::ExceptionCode::Interrupt, 0x08800040u, false);
        expect(vector == vr::psp::kGeneralExceptionVector, "interrupt vector");
        expect((cop0.status() & 0x2u) != 0u, "EXL latched");
        expect(cop0.epc() == 0x08800040u, "EPC recorded");
        expect(!cop0.interrupts_enabled(), "no nested interrupt while EXL set");
        expect(cop0.return_from_exception() == 0x08800040u, "ERET returns to EPC");
        expect((cop0.status() & 0x2u) == 0u, "EXL cleared by ERET");

        cop0.reset();
        cop0.set_status(0x00000001u); // IE, but no line registered and IM clear
        cop0.raise_line(vr::psp::kInterruptTimer0);
        expect(!cop0.interrupts_enabled(), "masked interrupt does not fire");
    }

    // ---- timers -------------------------------------------------------------
    {
        vr::psp::PspTimer timer;
        timer.reset();
        expect(timer.advance(500) == 0u, "no alarm before start");
        timer.start_alarm(0, 1000);
        expect(timer.alarm_running(0), "alarm running");
        const std::uint32_t fired = timer.advance(1500);
        expect((fired & vr::psp::kInterruptTimer0) != 0u, "timer 0 interrupt fires");
        expect(timer.counter_low() == 2000u, "counter advances");
        timer.stop_alarm(0);
        expect(timer.advance(5000) == 0u, "stopped alarm does not fire");

        std::uint32_t value = 0;
        expect(timer.read(vr::psp::PspTimer::kSysTimerBase, value) && value == 7000u, "sys timer MMIO read");
    }

    // ---- kernel: threads, HLE services, display ----------------------------
    {
        vr::psp::PspMemory memory;
        vr::psp::Cop0 cop0;
        vr::psp::PspKernel kernel(memory, cop0);

        const std::uint32_t first = kernel.create_thread("main", 0x08804000u, 0x08800000u, 0x20, 0x4000);
        const std::uint32_t second = kernel.create_thread("worker", 0x08805000u, 0x08800000u, 0x10, 0x2000);
        expect(first != 0u && second != 0u && first != second, "threads get unique ids");
        expect(kernel.start_thread(first), "start main thread");
        expect(kernel.current_thread_id() == first, "first started thread becomes current");
        expect(kernel.start_thread(second), "start worker thread");

        // Higher priority (lower number) is selected next.
        const vr::psp::Thread* next = kernel.select_next_thread();
        expect(next != nullptr && next->uid == second, "priority selects worker");

        // Delay moves the thread to Waiting and it wakes on time.
        const std::array<std::uint32_t, 4> delay_args{5000u, 0u, 0u, 0u};
        const auto delay = kernel.syscall(vr::psp::kVrSyscallDelayThread, delay_args);
        expect(delay.implemented && delay.value == 0, "delay thread implemented");
        expect(kernel.find_thread(second)->state == vr::psp::ThreadState::Waiting, "delayed thread waits");
        kernel.advance(6000);
        // The clock tick is a scheduling point: with no other runnable thread the
        // woken thread is resumed straight away, so either state is correct.
        const auto delayed_state = kernel.find_thread(second)->state;
        expect(delayed_state == vr::psp::ThreadState::Ready || delayed_state == vr::psp::ThreadState::Running,
               "delayed thread wakes");

        // Time services read the emulated clock.
        expect(kernel.syscall(vr::psp::kVrSyscallGetSystemTimeLow, {}) .value ==
                   static_cast<std::int32_t>(kernel.timer().counter_low()),
               "system time low");
        VR_STORE(memory.write_u32(0x08801000u, 0));
        VR_STORE(memory.write_u32(0x08801004u, 0));
        kernel.syscall(vr::psp::kVrSyscallGetSystemTimeWide, {0x08801000u, 0, 0, 0});
        std::uint32_t wide_low = 0;
            VR_STORE(memory.read_u32(0x08801000u, wide_low));
        expect(wide_low == static_cast<std::uint32_t>(kernel.timer().counter_wide()), "system time wide");

        // Display frame buffer round trip.
        kernel.syscall(vr::psp::kVrSyscallDisplaySetFrameBuf, {0x04000000u, 512u, 0u, 0u});
        expect(kernel.frame_buffer_address() == 0x04000000u && kernel.frame_buffer_stride() == 512u,
               "set frame buffer");
        kernel.syscall(vr::psp::kVrSyscallDisplayGetFrameBuf, {0x08801010u, 0x08801014u, 0x08801018u, 0u});
        std::uint32_t address = 0;
            VR_STORE(memory.read_u32(0x08801010u, address));
        expect(address == 0x04000000u, "get frame buffer");

        // Unknown service reports unimplemented instead of inventing success.
        const auto unknown = kernel.syscall(999u, {});
        expect(!unknown.implemented, "unknown service flagged unimplemented");
        expect(kernel.unimplemented_syscalls() == 1u, "unimplemented counter");

        // Exit game latches the stop request.
        kernel.syscall(vr::psp::kVrSyscallExitGame, {});
        expect(kernel.exit_requested(), "exit game latches");
    }

    // ---- CPU integration: syscall, COP0/COP2, break, interrupts -------------
    {
        vr::psp::PspMemory memory;
        vr::psp::MipsCpu cpu(memory);
        vr::psp::PspKernel kernel(memory, cpu.cop0());
        cpu.attach_kernel(&kernel);

        constexpr std::uint32_t kEntry = 0x08800000u;
        // syscall; mfc2 $t0, $s0; mtc2 $t1, $s1; mfc0 $t2, $13 (Cause); break
        cpu.load_words(kEntry, {
            0x0000000Cu, // SYSCALL
            0x48080000u, // MFC2 $8, $0
            0x48880000u | (0x09u << 11u), // MTC2 $9, $0 (bits of $9 into S0)
            0x40086800u, // MFC0 $8, $13
            0x0000000Du  // BREAK
        });
        cpu.reset(kEntry);

        kernel.advance(1234);
        cpu.set_reg(2u, vr::psp::kVrSyscallGetSystemTimeLow);
        expect(cpu.step() == vr::psp::CpuFault::None, "syscall executes");
        expect(cpu.reg(2u) == 1234u, "syscall result lands in $v0");

        cpu.vfpu().set_bits(0, 0x3F800000u); // 1.0f
        expect(cpu.step() == vr::psp::CpuFault::None, "mfc2 executes");
        expect(cpu.reg(8u) == 0x3F800000u, "mfc2 reads VFPU bits");

        cpu.set_reg(8u, 0x40400000u); // $t0 = 3.0f, the MTC2 source register
        expect(cpu.step() == vr::psp::CpuFault::None, "mtc2 executes");
        expect(cpu.vfpu().bits(9) == 0x40400000u, "mtc2 writes VFPU bits");

        expect(cpu.step() == vr::psp::CpuFault::None, "mfc0 executes");
        expect(cpu.reg(8u) == cpu.cop0().cause(), "mfc0 reads Cause");

        expect(cpu.step() == vr::psp::CpuFault::None, "break executes");
        expect(cpu.pc() == vr::psp::kGeneralExceptionVector, "break jumps to exception vector");
        expect((cpu.cop0().cause() & 0x7Cu) == (static_cast<std::uint32_t>(vr::psp::ExceptionCode::Breakpoint) << 2u),
               "cause records breakpoint");

        // ERET returns to EPC and clears EXL.
        cpu.cop0().write(vr::psp::kCop0Epc, kEntry + 8u);
        cpu.load_words(vr::psp::kGeneralExceptionVector, {0x42000018u});
        expect(cpu.step() == vr::psp::CpuFault::None, "eret executes");
        expect(cpu.pc() == kEntry + 8u, "eret resumes at EPC");
        expect((cpu.cop0().status() & 0x2u) == 0u, "eret clears EXL");

        // A timer interrupt is taken at the instruction boundary.
        cpu.reset(kEntry);
        cpu.load_words(kEntry, {0x00000000u}); // SLL $0, $0, 0 (NOP)
        cpu.cop0().set_status(0x00000001u);    // IE
        cpu.cop0().set_intc_enable(vr::psp::kInterruptTimer0);
        kernel.timer().start_alarm(0, 100);
        kernel.advance(200);
        expect(cpu.step() == vr::psp::CpuFault::None, "interrupt step");
        expect(cpu.pc() == vr::psp::kGeneralExceptionVector, "interrupt vectors");
        expect((cpu.cop0().cause() & 0x7Cu) == 0u, "cause records interrupt");

        // Syscall without a kernel is a fault, not silent success.
        vr::psp::MipsCpu lonely(memory);
        lonely.load_words(0x08801000u, {0x0000000Cu});
        lonely.reset(0x08801000u);
        expect(lonely.step() == vr::psp::CpuFault::NoKernelAttached, "syscall needs a kernel");
    }

    if (failures != 0) {
        std::cerr << failures << " kernel tests failed\n";
        return 1;
    }
    std::cout << "all kernel tests passed\n";
    return 0;
}
