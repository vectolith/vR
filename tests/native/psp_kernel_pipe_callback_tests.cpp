// Message pipes, and the guest-call path that callbacks and alarms run through.
// A handler is only real if the CPU enters it and comes back, so this drives a
// callback and an alarm through MipsCpu::step rather than calling the helper.
#include <array>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <string>

#include "mips_cpu.h"
#include "test_store.h"
#include "psp_cop0.h"
#include "psp_errors.h"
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

using vr::psp::HleResult;
using vr::psp::MipsCpu;
using vr::psp::PspKernel;
using vr::psp::VrSyscall;

HleResult call(PspKernel& kernel, VrSyscall number, std::uint32_t a0 = 0, std::uint32_t a1 = 0,
               std::uint32_t a2 = 0, std::uint32_t a3 = 0) {
    return kernel.syscall(static_cast<std::uint32_t>(number), std::array<std::uint32_t, 4>{a0, a1, a2, a3});
}

} // namespace

int main() {
    using namespace vr::psp;

    PspMemory memory;
    Cop0 cop0;
    PspKernel kernel(memory, cop0);

    // ---- message pipes --------------------------------------------------------
    const std::uint32_t name_address = PspMemory::kRamBase + 0x1200u;
    const char name[] = "pipe";
    for (std::size_t index = 0; index < sizeof(name); ++index) {
        VR_STORE(memory.write_u8(name_address + static_cast<std::uint32_t>(index), static_cast<std::uint8_t>(name[index])));
    }

    const std::uint32_t pipe = static_cast<std::uint32_t>(call(kernel, kVrSyscallCreateMsgPipe, name_address, 16).value);
    expect(pipe != 0, "a pipe gets a uid");
    expect(kernel.msg_pipes().size() == 1, "the pipe is in the table");

    const std::uint32_t source = PspMemory::kRamBase + 0x1000u;
    const std::uint32_t sink = PspMemory::kRamBase + 0x1100u;
    const std::string payload = "hello world";
    for (std::size_t index = 0; index < payload.size(); ++index) {
        VR_STORE(memory.write_u8(source + static_cast<std::uint32_t>(index), static_cast<std::uint8_t>(payload[index])));
    }

    expect(call(kernel, kVrSyscallSendMsgPipe, pipe, source, 11).value == 0, "an 11-byte send fits a 16-byte pipe");
    expect(call(kernel, kVrSyscallReceiveMsgPipe, pipe, sink, 16).value == 11, "the receive returns the message size");
    bool matched = true;
    for (std::size_t index = 0; index < payload.size(); ++index) {
        std::uint8_t byte = 0;
        if (!memory.read_u8(sink + static_cast<std::uint32_t>(index), byte) || byte != static_cast<std::uint8_t>(payload[index])) {
            matched = false;
        }
    }
    expect(matched, "the bytes crossed the pipe unchanged");
    expect(call(kernel, kVrSyscallReceiveMsgPipe, pipe, sink, 16, 1).value == vr::psp::kErrorWouldBlock,
           "a polling receive on an empty pipe would block");

    expect(call(kernel, kVrSyscallSendMsgPipe, pipe, source, 20).value == vr::psp::kErrorInvalidArgument,
           "a message larger than the pipe is refused");
    expect(call(kernel, kVrSyscallSendMsgPipe, pipe, source, 12).value == 0, "12 bytes fit");
    expect(call(kernel, kVrSyscallSendMsgPipe, pipe, source, 12, 1).value == vr::psp::kErrorWouldBlock,
           "a full pipe refuses a polled send");
    expect(call(kernel, kVrSyscallReceiveMsgPipe, pipe, sink, 12).value == 12, "draining frees the budget");
    expect(call(kernel, kVrSyscallDeleteMsgPipe, pipe).value == 0, "the pipe deletes");
    expect(kernel.msg_pipes().empty(), "the table empties");

    // ---- guest calls ----------------------------------------------------------
    // A handler at 0x08800100 that sets t0 = 7, t1 = 42 and returns through $ra.
    const std::uint32_t handler = PspMemory::kRamBase + 0x100u;
    const std::uint32_t main_entry = PspMemory::kRamBase + 0x400u;
    VR_STORE(memory.write_u32(handler + 0u, 0x24080007u));    // addiu t0, zero, 7
    VR_STORE(memory.write_u32(handler + 4u, 0x2409002Au));    // addiu t1, zero, 42
    VR_STORE(memory.write_u32(handler + 8u, 0x03E00008u));    // jr ra
    VR_STORE(memory.write_u32(handler + 12u, 0x00000000u));   // nop
    VR_STORE(memory.write_u32(main_entry + 0u, 0x240A0001u)); // addiu t2, zero, 1
    VR_STORE(memory.write_u32(main_entry + 4u, 0x240A0002u)); // addiu t2, zero, 2

    MipsCpu cpu(memory);
    cpu.attach_kernel(&kernel);
    cpu.reset(main_entry);

    kernel.queue_call(handler, 0x1234u, 0u, 0u);
    expect(kernel.pending_call_count() == 1, "the call is queued");
    cpu.step();
    expect(cpu.pc() == handler, "the first step enters the handler");
    expect(cpu.reg(4) == 0x1234u, "the argument lands in a0");
    expect(cpu.reg(31) == MipsCpu::kGuestCallReturn, "the return address is the sentinel");
    cpu.step();
    expect(cpu.reg(8) == 7u, "the handler's first instruction ran");
    cpu.step();   // addiu t1
    cpu.step();   // jr ra
    cpu.step();   // the delay-slot nop retires before the jump lands
    expect(cpu.pc() == MipsCpu::kGuestCallReturn, "jr ra reaches the sentinel");
    cpu.step();
    expect(cpu.pc() == main_entry, "the interrupted program resumes where it stopped");
    expect(cpu.reg(8) == 0u, "the handler's registers are not left behind");

    // ---- callbacks ------------------------------------------------------------
    const std::uint32_t callback = static_cast<std::uint32_t>(call(kernel, kVrSyscallCreateCallback, name_address, handler, 0u).value);
    expect(callback != 0, "a callback gets a uid");
    expect(kernel.callbacks().size() == 1, "the callback is registered");
    expect(call(kernel, kVrSyscallNotifyCallback, callback, 0x99u).value == 0, "notify queues the handler");
    expect(kernel.pending_call_count() == 1, "exactly one call is pending");
    cpu.step();
    expect(cpu.pc() == handler, "the CPU enters the callback");
    expect(cpu.reg(4) == 0x99u, "the notify argument is what the handler sees");
    expect(call(kernel, kVrSyscallDeleteCallback, callback).value == 0, "the callback deletes");
    expect(kernel.callbacks().empty(), "the callback table empties");

    // ---- alarms ---------------------------------------------------------------
    const std::uint64_t now = kernel.timer().counter_wide();
    const std::uint32_t alarm = static_cast<std::uint32_t>(call(kernel, kVrSyscallSetAlarm, 1000u, handler, 0x55u).value);
    expect(alarm != 0, "an alarm gets a uid");
    kernel.advance(500);
    expect(kernel.alarms().size() == 1, "an alarm before its time stays armed");
    kernel.advance(1000);
    expect(kernel.alarms().empty(), "an alarm fires once");
    expect(kernel.pending_call_count() >= 1, "the handler is queued when the alarm is due");
    expect(kernel.timer().counter_wide() > now, "the clock moved");
    cpu.step();
    expect(cpu.pc() == handler, "the alarm handler runs on the CPU");
    expect(cpu.reg(4) == 0x55u, "the alarm argument reaches the handler");

    if (failures == 0) {
        std::printf("psp_kernel_pipe_callback_tests: ok\n");
        return 0;
    }
    std::cerr << "psp_kernel_pipe_callback_tests: " << failures << " failure(s)\n";
    return 1;
}
