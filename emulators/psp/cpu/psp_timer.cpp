#include "psp_timer.h"

namespace vr::psp {
namespace {

constexpr std::uint32_t kAlarmLines[PspTimer::kAlarmCount] = {
    kInterruptTimer0, kInterruptTimer1, kInterruptTimer2, kInterruptTimer3
};

[[nodiscard]] int alarm_index_for(std::uint32_t address) noexcept {
    if (address < PspTimer::kAlarmBase) return -1;
    const std::uint32_t offset = address - PspTimer::kAlarmBase;
    const std::uint32_t index = offset / PspTimer::kAlarmStride;
    if (index >= static_cast<std::uint32_t>(PspTimer::kAlarmCount)) return -1;
    return static_cast<int>(index);
}

} // namespace

void PspTimer::reset() noexcept {
    counter_ = 0;
    for (auto& alarm : alarms_) {
        alarm.running = false;
        alarm.period = 0;
        alarm.next = 0;
    }
}

std::uint32_t PspTimer::advance(std::uint64_t microseconds) noexcept {
    std::uint32_t fired = 0;
    counter_ += microseconds;
    for (int i = 0; i < kAlarmCount; ++i) {
        auto& alarm = alarms_[static_cast<std::size_t>(i)];
        if (!alarm.running || alarm.period == 0) continue;
        if (counter_ >= alarm.next) {
            fired |= kAlarmLines[i];
            // Reschedule from the deadline so long advances do not drift.
            const std::uint64_t behind = counter_ - alarm.next;
            alarm.next += alarm.period * (behind / alarm.period + 1);
        }
    }
    return fired;
}

void PspTimer::start_alarm(int index, std::uint32_t period_microseconds) noexcept {
    if (index < 0 || index >= kAlarmCount) return;
    auto& alarm = alarms_[static_cast<std::size_t>(index)];
    if (period_microseconds == 0) {
        stop_alarm(index);
        return;
    }
    alarm.running = true;
    alarm.period = period_microseconds;
    alarm.next = counter_ + period_microseconds;
}

void PspTimer::stop_alarm(int index) noexcept {
    if (index < 0 || index >= kAlarmCount) return;
    auto& alarm = alarms_[static_cast<std::size_t>(index)];
    alarm.running = false;
    alarm.period = 0;
    alarm.next = 0;
}

bool PspTimer::alarm_running(int index) const noexcept {
    if (index < 0 || index >= kAlarmCount) return false;
    return alarms_[static_cast<std::size_t>(index)].running;
}

bool PspTimer::handles(std::uint32_t address) const noexcept {
    if (address >= kSysTimerBase && address < kSysTimerBase + 0x10u) return true;
    return alarm_index_for(address) >= 0;
}

bool PspTimer::read(std::uint32_t address, std::uint32_t& value) const noexcept {
    if (address >= kSysTimerBase && address < kSysTimerBase + 0x10u) {
        // 0x00 is the counter, 0x04 the target, 0x08 the current value. The
        // emulated clock has no separate target, so both report the counter.
        value = static_cast<std::uint32_t>(counter_);
        return true;
    }
    const int index = alarm_index_for(address);
    if (index < 0) return false;
    const auto& alarm = alarms_[static_cast<std::size_t>(index)];
    const std::uint32_t offset = (address - kAlarmBase) % kAlarmStride;
    switch (offset) {
    case 0x00: value = alarm.running ? 1u : 0u; return true;
    case 0x04: value = static_cast<std::uint32_t>(alarm.period); return true;
    default: value = 0; return true;
    }
}

bool PspTimer::write(std::uint32_t address, std::uint32_t value) noexcept {
    const int index = alarm_index_for(address);
    if (index < 0) return false;
    const std::uint32_t offset = (address - kAlarmBase) % kAlarmStride;
    switch (offset) {
    case 0x00:
        if (value != 0u) start_alarm(index, static_cast<std::uint32_t>(alarms_[static_cast<std::size_t>(index)].period));
        else stop_alarm(index);
        return true;
    case 0x04:
        if (alarms_[static_cast<std::size_t>(index)].running) start_alarm(index, value);
        else alarms_[static_cast<std::size_t>(index)].period = value;
        return true;
    default:
        return true;
    }
}

} // namespace vr::psp
