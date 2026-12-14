#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "../hw/psp_dmac.h"
#include "../memory/psp_memory.h"
#include "psp_cop0.h"
#include "psp_timer.h"

namespace vr::psp {

enum class ThreadState : std::uint8_t {
    Dormant,
    Ready,
    Running,
    Waiting,
    Dead
};

// A guest thread context. The Allegrex has 32 GPRs plus HI/LO; the VFPU file is
// shared and not saved per thread.
struct ThreadContext {
    std::array<std::uint32_t, 32> gpr{};
    std::uint32_t pc{0};
    std::uint32_t hi{0};
    std::uint32_t lo{0};
};

struct Thread {
    std::uint32_t uid{0};
    std::string name;
    std::uint32_t entry{0};
    std::uint32_t gp{0};
    std::int32_t priority{0x20};
    std::uint32_t stack_size{0};
    ThreadState state{ThreadState::Dormant};
    ThreadContext context{};
    std::uint64_t wake_at_us{0};
};

// Result of an HLE call. implemented is false for calls this core does not model,
// which the CPU turns into a documented error return so guest code can react.
struct HleResult {
    std::int32_t value{0};
    bool implemented{false};
};

// vR HLE ABI numbers.
//
// These are vR's internal service indices, not Sony syscall numbers. Guest code
// reaches them through the syscall instruction once the NID import resolver maps
// real imports onto this table; until then tests and the boot harness call them
// directly. Keeping them separate means no fabricated Sony constants live here.
enum VrSyscall : std::uint32_t {
    kVrSyscallDelayThread = 1,
    kVrSyscallGetSystemTimeLow = 2,
    kVrSyscallGetSystemTimeWide = 3,
    kVrSyscallExitThread = 4,
    kVrSyscallExitGame = 5,
    kVrSyscallCreateThread = 6,
    kVrSyscallStartThread = 7,
    kVrSyscallDeleteThread = 8,
    kVrSyscallSleepThread = 9,
    kVrSyscallGetThreadId = 10,
    kVrSyscallDisplaySetFrameBuf = 11,
    kVrSyscallDisplayGetFrameBuf = 12,
    kVrSyscallCtrlPeekBufferPositive = 13,
    kVrSyscallIoOpen = 14,
    kVrSyscallIoClose = 15,
    kVrSyscallIoRead = 16,
    kVrSyscallIoWrite = 17,
    kVrSyscallIoSeek = 18,
    kVrSyscallCount = 19
};

// Kernel state: the emulated clock, COP0, the thread table, the display state,
// and the HLE service table. Graphics and audio remain with the GE; this owns
// everything a guest kernel call needs to observe.
class PspKernel {
public:
    PspKernel(PspMemory& memory, Cop0& cop0);

    void reset();

    [[nodiscard]] PspTimer& timer() noexcept { return timer_; }
    [[nodiscard]] const PspTimer& timer() const noexcept { return timer_; }
    [[nodiscard]] Dmac& dmac() noexcept { return dmac_; }
    [[nodiscard]] const Dmac& dmac() const noexcept { return dmac_; }
    [[nodiscard]] Cop0& cop0() noexcept { return cop0_; }
    [[nodiscard]] const Cop0& cop0() const noexcept { return cop0_; }

    // Advances the clock and wakes any thread whose delay expired. Interrupt
    // lines that fired are merged into COP0 and returned.
    std::uint32_t advance(std::uint64_t microseconds);

    // Threads.
    [[nodiscard]] std::uint32_t create_thread(const std::string& name, std::uint32_t entry,
                                              std::uint32_t gp, std::int32_t priority,
                                              std::uint32_t stack_size);
    bool start_thread(std::uint32_t uid);
    bool delete_thread(std::uint32_t uid);
    [[nodiscard]] Thread* find_thread(std::uint32_t uid);
    [[nodiscard]] const Thread* find_thread(std::uint32_t uid) const;
    [[nodiscard]] Thread* current_thread();
    [[nodiscard]] const Thread* current_thread() const;
    [[nodiscard]] Thread* select_next_thread();
    [[nodiscard]] std::uint32_t thread_count() const noexcept { return static_cast<std::uint32_t>(threads_.size()); }
    [[nodiscard]] std::uint32_t current_thread_id() const noexcept { return current_; }

    // Display state as configured through HLE.
    void set_frame_buffer(std::uint32_t address, std::uint32_t stride, std::uint32_t pixel_format);
    [[nodiscard]] std::uint32_t frame_buffer_address() const noexcept { return frame_buffer_.address; }
    [[nodiscard]] std::uint32_t frame_buffer_stride() const noexcept { return frame_buffer_.stride; }
    [[nodiscard]] std::uint32_t frame_buffer_format() const noexcept { return frame_buffer_.format; }

    // Executes one HLE service. arguments are the four guest argument registers.
    HleResult syscall(std::uint32_t number, const std::array<std::uint32_t, 4>& arguments);

    // MMIO routing for the timer block. Returns false for addresses this kernel
    // does not own, so the bus can report an unhandled access.
    [[nodiscard]] bool read_mmio(std::uint32_t address, std::uint32_t& value) const noexcept;
    [[nodiscard]] bool write_mmio(std::uint32_t address, std::uint32_t value) noexcept;

    // True when the last HLE call asked the runtime to stop.
    [[nodiscard]] bool exit_requested() const noexcept { return exit_requested_; }
    void clear_exit_request() noexcept { exit_requested_ = false; }

    [[nodiscard]] std::uint32_t unimplemented_syscalls() const noexcept { return unimplemented_syscalls_; }

private:
    struct FrameBuffer {
        std::uint32_t address{0};
        std::uint32_t stride{272};
        std::uint32_t format{0};
    };

    [[nodiscard]] std::string read_c_string(std::uint32_t address) const;
    void wake_delayed_threads();
    // Picks the next runnable thread for its side effect only.
    void reschedule();

    PspMemory& memory_;
    Cop0& cop0_;
    PspTimer timer_;
    Dmac dmac_;
    FrameBuffer frame_buffer_{};
    std::vector<Thread> threads_{};
    std::uint32_t current_{0};
    std::uint32_t next_uid_{1};
    bool exit_requested_{false};
    std::uint32_t unimplemented_syscalls_{0};
};

} // namespace vr::psp
