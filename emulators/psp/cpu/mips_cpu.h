#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include "../memory/psp_memory.h"
#include "psp_cop0.h"
#include "psp_vfpu.h"
#include "psp_vfpu_decode.h"
#include "psp_vfpu_exec.h"

namespace vr::psp {

class PspKernel;

enum class CpuFault : std::uint8_t {
    None,
    MisalignedInstruction,
    InstructionOutOfRange,
    MisalignedData,
    DataOutOfRange,
    ReservedInstruction,
    ControlTransferInDelaySlot,
    ArithmeticOverflow,
    // Raised when a syscall, break, or coprocessor instruction runs without the
    // subsystem it needs attached (no kernel, or no VFPU decode).
    NoKernelAttached,
    UnsupportedCoprocessor
};

    class MipsCpu {
    public:
        // vR's own return address for a kernel-initiated guest call. It is not a Sony
        // constant: a handler returns here and the CPU restores the interrupted state,
        // which is why the address sits at the top of the user partition.
        static constexpr std::uint32_t kGuestCallReturn = 0x03FFFFF0u;

    explicit MipsCpu(std::size_t memory_size = 2 * 1024 * 1024);
    explicit MipsCpu(PspMemory& memory);

    void reset(std::uint32_t entry_point = 0);
    bool load_words(std::uint32_t address, const std::vector<std::uint32_t>& words);

    CpuFault step();

    [[nodiscard]] std::uint32_t reg(std::uint32_t index) const;
    void set_reg(std::uint32_t index, std::uint32_t value);
    [[nodiscard]] std::uint32_t pc() const noexcept { return pc_; }
    [[nodiscard]] std::uint32_t hi() const noexcept { return hi_; }
    [[nodiscard]] std::uint32_t lo() const noexcept { return lo_; }
    [[nodiscard]] CpuFault fault() const noexcept { return fault_; }

    // Attaches the kernel/HLE services. Syscall instructions dispatch into it,
    // timer interrupts merge into COP0, and MMIO reads and writes route through it.
    void attach_kernel(PspKernel* kernel) noexcept { kernel_ = kernel; }
    [[nodiscard]] PspKernel* kernel() const noexcept { return kernel_; }

    [[nodiscard]] Cop0& cop0() noexcept { return cop0_; }
    [[nodiscard]] const Cop0& cop0() const noexcept { return cop0_; }
    [[nodiscard]] Vfpu& vfpu() noexcept { return vfpu_; }
    [[nodiscard]] const Vfpu& vfpu() const noexcept { return vfpu_; }

    [[nodiscard]] bool read_u8(std::uint32_t address, std::uint8_t& value) const;
    [[nodiscard]] bool read_u16(std::uint32_t address, std::uint16_t& value) const;
    [[nodiscard]] bool read_u32(std::uint32_t address, std::uint32_t& value) const;
    [[nodiscard]] bool write_u8(std::uint32_t address, std::uint8_t value);
    [[nodiscard]] bool write_u16(std::uint32_t address, std::uint16_t value);
    [[nodiscard]] bool write_u32(std::uint32_t address, std::uint32_t value);

private:
    [[nodiscard]] bool fetch(std::uint32_t address, std::uint32_t& instruction) const;
    [[nodiscard]] bool valid_range(std::uint32_t address, std::size_t width) const;
        void branch_to(std::uint32_t target, bool executing_delay_slot);
        // Enters a queued callback or alarm handler, or returns from one. Returns true
        // when it consumed the step.
        bool service_guest_calls();

    std::vector<std::uint8_t> memory_;
    PspMemory* bus_{nullptr};
    PspKernel* kernel_{nullptr};
    Cop0 cop0_{};
    Vfpu vfpu_{};
    VfpuExecutor vfpu_exec_{vfpu_};
    std::uint32_t registers_[32]{};
    std::uint32_t pc_{0};
    std::uint32_t next_pc_{4};
    std::uint32_t hi_{0};
    std::uint32_t lo_{0};
    CpuFault fault_{CpuFault::None};
    bool in_delay_slot_{false};
    bool branch_scheduled_{false};
};

} // namespace vr::psp
