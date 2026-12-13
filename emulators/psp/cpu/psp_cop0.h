#pragma once

#include <cstdint>

namespace vr::psp {

// COP0 exception codes as encoded in Cause.ExcCode.
enum class ExceptionCode : std::uint8_t {
    Interrupt = 0,
    AddressErrorLoad = 4,
    AddressErrorStore = 5,
    Syscall = 8,
    Breakpoint = 9,
    ReservedInstruction = 10,
    CoprocessorUnusable = 11,
    Overflow = 12
};

// Allegrex COP0 register indices reachable through MFC0/MTC0.
enum Cop0Register : std::uint32_t {
    kCop0Status = 12,
    kCop0Cause = 13,
    kCop0Epc = 14,
    kCop0BadVAddr = 8,
    kCop0Count = 9,
    kCop0Compare = 11,
    kCop0Config = 16,
    kCop0PrId = 15
};

// The general exception vector used by the Allegrex core.
inline constexpr std::uint32_t kGeneralExceptionVector = 0x80000080u;

// Software interrupt lines the GE, timers, and HLE services raise. The numeric
// values match the bits of IntC/Status.IM on the hardware.
enum InterruptLine : std::uint32_t {
    kInterruptGpio = 1u << 4,
    kInterruptAta = 1u << 5,
    kInterruptUmd = 1u << 6,
    kInterruptMscmdc0 = 1u << 7,
    kInterruptMscmdc1 = 1u << 8,
    kInterruptMscmdc2 = 1u << 9,
    kInterruptWlan = 1u << 10,
    kInterruptAudio = 1u << 11,
    kInterruptUsb = 1u << 12,
    kInterruptDisplay = 1u << 14,
    kInterruptTimer0 = 1u << 18,
    kInterruptTimer1 = 1u << 19,
    kInterruptTimer2 = 1u << 20,
    kInterruptTimer3 = 1u << 21,
    kInterruptGe = 1u << 30
};

// Allegrex privileged state: Status, Cause, EPC, BadVAddr, Count/Compare.
//
// The core only models what a kernel needs to observe: interrupt enable, the
// exception level latch, the pending interrupt mask, and the exception history
// registers. No cache or TLB state is kept because the Allegrex memory map is
// fixed and unmapped.
class Cop0 {
public:
    void reset() noexcept;

    [[nodiscard]] std::uint32_t read(std::uint32_t index) const noexcept;
    void write(std::uint32_t index, std::uint32_t value) noexcept;

    [[nodiscard]] std::uint32_t status() const noexcept { return status_; }
    void set_status(std::uint32_t value) noexcept { status_ = value; }
    [[nodiscard]] std::uint32_t cause() const noexcept { return cause_; }
    [[nodiscard]] std::uint32_t epc() const noexcept { return epc_; }
    [[nodiscard]] std::uint32_t bad_vaddr() const noexcept { return bad_vaddr_; }
    [[nodiscard]] std::uint32_t count() const noexcept { return count_; }
    [[nodiscard]] std::uint32_t compare() const noexcept { return compare_; }

    // True when the core may take an interrupt: Status.IE set, not already in an
    // exception (Status.EXL clear), and the pending mask intersects Status.IM.
    // IntC enable mask: the lines a handler has registered for. Status.IM only
    // covers the first eight lines, so higher sources such as the timers and the
    // GE are enabled here, which is what sceKernelRegisterIntrHandler does.
    void set_intc_enable(std::uint32_t mask) noexcept { intc_enable_ = mask; }
    [[nodiscard]] std::uint32_t intc_enable() const noexcept { return intc_enable_; }

    [[nodiscard]] bool interrupts_enabled() const noexcept;
    [[nodiscard]] bool exception_pending() const noexcept;

    // Raises an exception: latches EXL, records EPC/Cause/BadVAddr, and returns
    // the vector the core must jump to. Clears the cause code afterwards so the
    // pending state is observable exactly once.
    [[nodiscard]] std::uint32_t raise(
        ExceptionCode code, std::uint32_t epc, bool in_delay_slot, std::uint32_t bad_address = 0u) noexcept;

    // ERET/RFE: returns the address to resume at and clears EXL.
    [[nodiscard]] std::uint32_t return_from_exception() noexcept;

    void advance_count(std::uint32_t instructions) noexcept;
    void set_pending_mask(std::uint32_t mask) noexcept { pending_ = mask; }
    [[nodiscard]] std::uint32_t pending_mask() const noexcept { return pending_; }
    void raise_line(InterruptLine line) noexcept { pending_ |= static_cast<std::uint32_t>(line); }
    void clear_line(InterruptLine line) noexcept { pending_ &= ~static_cast<std::uint32_t>(line); }

private:
    static constexpr std::uint32_t kStatusIe = 1u << 0;
    static constexpr std::uint32_t kStatusExl = 1u << 1;
    static constexpr std::uint32_t kStatusImMask = 0xFFu << 8;

    std::uint32_t status_{0};
    std::uint32_t cause_{0};
    std::uint32_t epc_{0};
    std::uint32_t bad_vaddr_{0};
    std::uint32_t count_{0};
    std::uint32_t compare_{0};
    std::uint32_t pending_{0};
    std::uint32_t intc_enable_{0};
    std::uint32_t exception_code_{0};
    bool exception_taken_{false};
};

} // namespace vr::psp
