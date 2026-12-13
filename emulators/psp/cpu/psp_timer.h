#pragma once

#include <array>
#include <cstdint>

#include "psp_cop0.h"

namespace vr::psp {

// SYS_TIMER plus the four alarm timers, driven by the emulated 1 MHz clock.
//
// The counter is free running and wraps at 2^32 like the hardware; the 64-bit
// wide view is what sceKernelGetSystemTimeWide reports. Alarm timers compare
// against the low 16 bits of the counter and raise their interrupt line once per
// period until stopped.
class PspTimer {
public:
    static constexpr std::uint64_t kTicksPerSecond = 1000000u;
    static constexpr int kAlarmCount = 4;

    void reset() noexcept;

    // Advances the clock by microseconds. Returns the interrupt lines that fired
    // during the advance, which the caller merges into Cop0.
    [[nodiscard]] std::uint32_t advance(std::uint64_t microseconds) noexcept;

    [[nodiscard]] std::uint32_t counter_low() const noexcept { return static_cast<std::uint32_t>(counter_); }
    [[nodiscard]] std::uint64_t counter_wide() const noexcept { return counter_; }

    // Alarm programming. Period of 0 stops the alarm.
    void start_alarm(int index, std::uint32_t period_microseconds) noexcept;
    void stop_alarm(int index) noexcept;
    [[nodiscard]] bool alarm_running(int index) const noexcept;

    // MMIO map. Addresses outside the timer blocks are reported as unhandled.
    [[nodiscard]] bool handles(std::uint32_t address) const noexcept;
    [[nodiscard]] bool read(std::uint32_t address, std::uint32_t& value) const noexcept;
    [[nodiscard]] bool write(std::uint32_t address, std::uint32_t value) noexcept;

    static constexpr std::uint32_t kSysTimerBase = 0xBC600000u;
    static constexpr std::uint32_t kAlarmBase = 0xBC800000u;
    static constexpr std::uint32_t kAlarmStride = 0x20u;

private:
    struct Alarm {
        bool running{false};
        std::uint64_t period{0};
        std::uint64_t next{0};
    };

    std::uint64_t counter_{0};
    std::array<Alarm, kAlarmCount> alarms_{};
};

} // namespace vr::psp
