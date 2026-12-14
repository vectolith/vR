#include "psp_kernel.h"

#include <algorithm>
#include <cstring>

namespace vr::psp {
namespace {

constexpr std::int32_t kErrorInvalidArgument = static_cast<std::int32_t>(0x800200D9u);
constexpr std::int32_t kErrorNotFound = static_cast<std::int32_t>(0x800201A8u);
constexpr std::int32_t kErrorUnsupported = static_cast<std::int32_t>(0x8002013Au);

constexpr std::uint32_t kStackAlignment = 0x100u;
constexpr std::uint32_t kDefaultStackSize = 0x40000u;

} // namespace

PspKernel::PspKernel(PspMemory& memory, Cop0& cop0) : memory_(memory), cop0_(cop0), dmac_(memory) { reset(); }

void PspKernel::reset() {
    timer_.reset();
    dmac_.reset();
    cop0_.reset();
    frame_buffer_ = FrameBuffer{};
    threads_.clear();
    current_ = 0;
    next_uid_ = 1;
    exit_requested_ = false;
    unimplemented_syscalls_ = 0;
}

std::uint32_t PspKernel::advance(std::uint64_t microseconds) {
    const std::uint32_t fired = timer_.advance(microseconds);
    cop0_.set_pending_mask(cop0_.pending_mask() | fired);
    wake_delayed_threads();
    return fired;
}

void PspKernel::wake_delayed_threads() {
    const std::uint64_t now = timer_.counter_wide();
    for (auto& thread : threads_) {
        if (thread.state == ThreadState::Waiting && thread.wake_at_us <= now) {
            thread.state = ThreadState::Ready;
            thread.wake_at_us = 0;
        }
    }
}

std::uint32_t PspKernel::create_thread(const std::string& name, std::uint32_t entry,
                                       std::uint32_t gp, std::int32_t priority,
                                       std::uint32_t stack_size) {
    Thread thread{};
    thread.uid = next_uid_++;
    thread.name = name;
    thread.entry = entry & ~3u;
    thread.gp = gp;
    thread.priority = priority;
    thread.stack_size = stack_size == 0 ? kDefaultStackSize : ((stack_size + kStackAlignment - 1u) & ~(kStackAlignment - 1u));
    thread.state = ThreadState::Dormant;
    thread.context.pc = thread.entry;
    thread.context.gpr[28] = gp;
    threads_.push_back(thread);
    return threads_.back().uid;
}

bool PspKernel::start_thread(std::uint32_t uid) {
    Thread* thread = find_thread(uid);
    if (thread == nullptr || thread->state == ThreadState::Dead) return false;
    thread->state = ThreadState::Ready;
    thread->context.pc = thread->entry;
    if (current_ == 0) {
        current_ = uid;
        thread->state = ThreadState::Running;
    }
    return true;
}

bool PspKernel::delete_thread(std::uint32_t uid) {
    const auto it = std::find_if(threads_.begin(), threads_.end(),
                                 [uid](const Thread& thread) { return thread.uid == uid; });
    if (it == threads_.end()) return false;
    it->state = ThreadState::Dead;
        if (current_ == uid) {
            current_ = 0;
            reschedule();
        }
    return true;
}

Thread* PspKernel::find_thread(std::uint32_t uid) {
    for (auto& thread : threads_) {
        if (thread.uid == uid) return &thread;
    }
    return nullptr;
}

const Thread* PspKernel::find_thread(std::uint32_t uid) const {
    for (const auto& thread : threads_) {
        if (thread.uid == uid) return &thread;
    }
    return nullptr;
}

Thread* PspKernel::current_thread() { return find_thread(current_); }
const Thread* PspKernel::current_thread() const { return find_thread(current_); }

Thread* PspKernel::select_next_thread() {
    // Lower priority values run first, matching the guest scheduler.
    Thread* best = nullptr;
    for (auto& thread : threads_) {
        if (thread.state != ThreadState::Ready) continue;
        if (best == nullptr || thread.priority < best->priority) best = &thread;
    }
    if (best == nullptr) {
        current_ = 0;
        return nullptr;
    }
    if (Thread* previous = current_thread(); previous != nullptr && previous->state == ThreadState::Running) {
        previous->state = ThreadState::Ready;
    }
    best->state = ThreadState::Running;
    current_ = best->uid;
    return best;
}

void PspKernel::reschedule() {
    [[maybe_unused]] Thread* const resumed = select_next_thread();
}

void PspKernel::set_frame_buffer(std::uint32_t address, std::uint32_t stride, std::uint32_t pixel_format) {
    frame_buffer_.address = address;
    frame_buffer_.stride = stride;
    frame_buffer_.format = pixel_format;
}

std::string PspKernel::read_c_string(std::uint32_t address) const {
    std::string text;
    for (std::uint32_t offset = 0; offset < 256u; ++offset) {
        std::uint8_t value = 0;
        if (!memory_.read_u8(address + offset, value)) break;
        if (value == 0u) break;
        text.push_back(static_cast<char>(value));
    }
    return text;
}

bool PspKernel::read_mmio(std::uint32_t address, std::uint32_t& value) const noexcept {
    if (timer_.handles(address)) return timer_.read(address, value);
    if (dmac_.contains(address)) return dmac_.read_u32(address, value);
    return false;
}

bool PspKernel::write_mmio(std::uint32_t address, std::uint32_t value) noexcept {
    if (timer_.handles(address)) return timer_.write(address, value);
    if (dmac_.contains(address)) return dmac_.write_u32(address, value);
    return false;
}

HleResult PspKernel::syscall(std::uint32_t number, const std::array<std::uint32_t, 4>& arguments) {
    const std::uint32_t a0 = arguments[0];
    const std::uint32_t a1 = arguments[1];
    const std::uint32_t a2 = arguments[2];

    switch (number) {
    case kVrSyscallDelayThread: {
        Thread* thread = current_thread();
        if (thread != nullptr) {
            thread->state = ThreadState::Waiting;
                thread->wake_at_us = timer_.counter_wide() + a0;
                reschedule();
        }
        return {0, true};
    }
    case kVrSyscallGetSystemTimeLow:
        return {static_cast<std::int32_t>(timer_.counter_low()), true};
    case kVrSyscallGetSystemTimeWide: {
            const std::uint64_t wide = timer_.counter_wide();
            if (a0 != 0u) {
                const bool low = memory_.write_u32(a0, static_cast<std::uint32_t>(wide));
                const bool high = memory_.write_u32(a0 + 4u, static_cast<std::uint32_t>(wide >> 32u));
                if (!low || !high) return {kErrorInvalidArgument, true};
            }
            return {0, true};
    }
    case kVrSyscallExitThread: {
            if (Thread* thread = current_thread(); thread != nullptr) thread->state = ThreadState::Dead;
            reschedule();
            return {0, true};
    }
    case kVrSyscallExitGame:
        exit_requested_ = true;
        return {0, true};
    case kVrSyscallCreateThread: {
        const std::string name = read_c_string(a0);
        const std::uint32_t entry = a1;
        const std::int32_t priority = static_cast<std::int32_t>(a2);
        const std::uint32_t stack_size = arguments[3];
        if (entry == 0u) return {kErrorInvalidArgument, true};
        return {static_cast<std::int32_t>(create_thread(name, entry, 0u, priority, stack_size)), true};
    }
    case kVrSyscallStartThread: {
        const std::uint32_t uid = a0;
        return {start_thread(uid) ? 0 : kErrorNotFound, true};
    }
    case kVrSyscallDeleteThread: {
        const std::uint32_t uid = a0 == 0u ? current_ : a0;
        return {delete_thread(uid) ? 0 : kErrorNotFound, true};
    }
    case kVrSyscallSleepThread: {
        if (Thread* thread = current_thread(); thread != nullptr) {
                thread->state = ThreadState::Waiting;
                thread->wake_at_us = ~0ull;
                reschedule();
        }
        return {0, true};
    }
    case kVrSyscallGetThreadId:
        return {static_cast<std::int32_t>(current_), true};
    case kVrSyscallDisplaySetFrameBuf:
        set_frame_buffer(a0, a1, a2);
        return {0, true};
    case kVrSyscallDisplayGetFrameBuf: {
            bool stored = true;
            if (a0 != 0u) stored = memory_.write_u32(a0, frame_buffer_.address) && stored;
            if (a1 != 0u) stored = memory_.write_u32(a1, frame_buffer_.stride) && stored;
            if (a2 != 0u) stored = memory_.write_u32(a2, frame_buffer_.format) && stored;
            if (!stored) return {kErrorInvalidArgument, true};
            return {0, true};
    }
    case kVrSyscallCtrlPeekBufferPositive: {
        // No controller backend is attached yet, so the buffer reports "no input"
        // rather than a stale or invented state.
            if (a0 != 0u) {
                for (std::uint32_t offset = 0; offset < 16u; offset += 4u) {
                    if (!memory_.write_u32(a0 + offset, 0u)) return {kErrorInvalidArgument, true};
                }
            }
            return {0, true};
    }
    case kVrSyscallIoOpen: {
        // The virtual file system is not mounted yet; report a missing file so the
        // guest takes its documented error path instead of reading garbage.
        (void)a1;
        return {kErrorNotFound, true};
    }
    case kVrSyscallIoClose:
        return {kErrorNotFound, true};
    case kVrSyscallIoRead:
    case kVrSyscallIoWrite:
        return {kErrorNotFound, true};
    case kVrSyscallIoSeek:
        return {kErrorNotFound, true};
    default:
        ++unimplemented_syscalls_;
        return {kErrorUnsupported, false};
    }
}

} // namespace vr::psp
