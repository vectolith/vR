#include "psp_kernel.h"

#include <cstring>

#include <ctime>

#include <algorithm>
#include <limits>
#include <cstring>

namespace vr::psp {
namespace {

constexpr std::uint32_t kStackAlignment = 0x100u;
constexpr std::uint32_t kDefaultStackSize = 0x40000u;
constexpr std::uint32_t kHeapAlignment = 16u;
constexpr std::uint32_t kEventFlagClearBit = 0x80000000u;
constexpr std::uint32_t kEventFlagTimeoutMask = 0x7FFFFFFFu;

} // namespace

PspKernel::PspKernel(PspMemory& memory, Cop0& cop0) : memory_(memory), cop0_(cop0), dmac_(memory) { reset(); }

void PspKernel::reset() {
    timer_.reset();
    dmac_.reset();
    cop0_.reset();
    vfs_.unmount();
    frame_buffer_ = FrameBuffer{};
    threads_.clear();
    semaphores_.clear();
    mutexes_.clear();
    event_flags_.clear();
    modules_.clear();
    blocks_.clear();
    heap_base_ = 0;
    heap_size_ = 0;
    context_generation_ = 0;
    current_ = 0;
    next_uid_ = 1;
    exit_requested_ = false;
    unimplemented_syscalls_ = 0;
}

std::uint32_t PspKernel::advance(std::uint64_t microseconds) {
    const std::uint32_t fired = timer_.advance(microseconds);
        cop0_.set_pending_mask(cop0_.pending_mask() | fired);
            fire_due_alarms();
            fire_due_vtimers(microseconds);
            wake_expired_threads();
    // A timeout is a scheduling point: if the thread that was running is gone,
    // pick up whatever the clock just released; otherwise only preempt for a
    // strictly better priority.
    if (current_thread() == nullptr) {
        reschedule();
    } else {
        preempt();
    }
    return fired;
}

// ---- scheduling ------------------------------------------------------------

void PspKernel::make_ready(Thread& thread) {
    thread.state = ThreadState::Ready;
    thread.wait_kind = WaitKind::None;
    thread.wait_object = 0;
    thread.wait_deadline_us = 0;
}

void PspKernel::wake_expired_threads() {
    const std::uint64_t now = timer_.counter_wide();
    for (auto& thread : threads_) {
        if (thread.state != ThreadState::Waiting) continue;
        if (thread.wait_deadline_us == 0 || thread.wait_deadline_us > now) continue;

        // A sync wait that times out reports it; a delay or sleep just resumes.
        const bool sync_wait = thread.wait_kind == WaitKind::Semaphore || thread.wait_kind == WaitKind::Mutex ||
                               thread.wait_kind == WaitKind::EventFlag;
        if (sync_wait) {
            if (thread.wait_kind == WaitKind::Semaphore) {
                if (Semaphore* semaphore = find_semaphore(thread.wait_object); semaphore != nullptr) {
                    semaphore->waiters.erase(std::remove(semaphore->waiters.begin(), semaphore->waiters.end(), thread.uid),
                                             semaphore->waiters.end());
                }
            } else if (thread.wait_kind == WaitKind::Mutex) {
                if (Mutex* mutex = find_mutex(thread.wait_object); mutex != nullptr) {
                    mutex->waiters.erase(std::remove(mutex->waiters.begin(), mutex->waiters.end(), thread.uid),
                                         mutex->waiters.end());
                }
            } else if (thread.wait_kind == WaitKind::EventFlag) {
                if (EventFlag* flag = find_event_flag(thread.wait_object); flag != nullptr) {
                    flag->waiters.erase(std::remove_if(flag->waiters.begin(), flag->waiters.end(),
                                                       [uid = thread.uid](const EventWaiter& waiter) {
                                                           return waiter.uid == uid;
                                                       }),
                                        flag->waiters.end());
                }
            }
            thread.context.gpr[2] = static_cast<std::uint32_t>(kErrorWaitTimeout);
        } else {
            thread.context.gpr[2] = 0u;
        }
        make_ready(thread);
    }
}

void PspKernel::block_current(WaitKind kind, std::uint32_t object, std::uint64_t timeout_us) {
    Thread* thread = current_thread();
    if (thread == nullptr) return;
    thread->state = ThreadState::Waiting;
    thread->wait_kind = kind;
    thread->wait_object = object;
    thread->wait_deadline_us = timeout_us == 0 ? 0 : timer_.counter_wide() + timeout_us;
    reschedule();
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
    // 29 is the guest stack pointer; the stack sits at the top of the allocated
    // region and grows down.
    thread.context.gpr[29] = thread.entry + thread.stack_size;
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
        ++context_generation_;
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

void PspKernel::switch_to(Thread& thread) {
    if (Thread* previous = current_thread(); previous != nullptr && previous->state == ThreadState::Running) {
        previous->state = ThreadState::Ready;
    }
    thread.state = ThreadState::Running;
    current_ = thread.uid;
    ++context_generation_;
}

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
    switch_to(*best);
    return best;
}

void PspKernel::reschedule() {
    [[maybe_unused]] Thread* const resumed = select_next_thread();
}

void PspKernel::preempt() {
    Thread* running = current_thread();
    if (running == nullptr || running->state != ThreadState::Running) {
        reschedule();
        return;
    }
    Thread* best = nullptr;
    for (auto& thread : threads_) {
        if (thread.state != ThreadState::Ready) continue;
        if (best == nullptr || thread.priority < best->priority) best = &thread;
    }
    if (best != nullptr && best->priority < running->priority) switch_to(*best);
}

void PspKernel::store_current_context(const ThreadContext& context) {
    if (Thread* thread = current_thread(); thread != nullptr) thread->context = context;
}

// ---- synchronisation objects ----------------------------------------------

std::uint32_t PspKernel::create_semaphore(const std::string& name, std::int32_t initial, std::int32_t max_count) {
    if (max_count <= 0 || initial < 0 || initial > max_count) return 0;
    Semaphore semaphore{};
    semaphore.uid = next_uid_++;
    semaphore.name = name;
    semaphore.count = initial;
    semaphore.max_count = max_count;
    semaphores_.push_back(semaphore);
    return semaphores_.back().uid;
}

std::uint32_t PspKernel::create_mutex(const std::string& name) {
    Mutex mutex{};
    mutex.uid = next_uid_++;
    mutex.name = name;
    mutexes_.push_back(mutex);
    return mutexes_.back().uid;
}

std::uint32_t PspKernel::create_event_flag(const std::string& name, std::uint32_t bits) {
    EventFlag flag{};
    flag.uid = next_uid_++;
    flag.name = name;
    flag.bits = bits;
    event_flags_.push_back(flag);
    return event_flags_.back().uid;
}

Semaphore* PspKernel::find_semaphore(std::uint32_t uid) {
    for (auto& semaphore : semaphores_) {
        if (semaphore.uid == uid) return &semaphore;
    }
    return nullptr;
}

Mutex* PspKernel::find_mutex(std::uint32_t uid) {
    for (auto& mutex : mutexes_) {
        if (mutex.uid == uid) return &mutex;
    }
    return nullptr;
}

EventFlag* PspKernel::find_event_flag(std::uint32_t uid) {
    for (auto& flag : event_flags_) {
        if (flag.uid == uid) return &flag;
    }
    return nullptr;
}

    // ---- message pipes --------------------------------------------------------

    std::uint32_t PspKernel::create_msg_pipe(const std::string& name, std::uint32_t capacity) {
        if (capacity == 0) return 0;
        MsgPipe pipe{};
        pipe.uid = next_uid_++;
        pipe.name = name;
        pipe.capacity = capacity;
        msg_pipes_.push_back(pipe);
        return msg_pipes_.back().uid;
    }

    MsgPipe* PspKernel::find_msg_pipe(std::uint32_t uid) {
        for (auto& pipe : msg_pipes_) {
            if (pipe.uid == uid) return &pipe;
        }
        return nullptr;
    }

    bool PspKernel::delete_msg_pipe(std::uint32_t uid) {
        MsgPipe* pipe = find_msg_pipe(uid);
        if (pipe == nullptr) return false;
        // A thread blocked on a pipe that disappears wakes with not-found rather
        // than sleeping forever on an object that no longer exists.
        for (const PipeWaiter& waiter : pipe->senders) {
            if (Thread* thread = find_thread(waiter.uid); thread != nullptr) {
                thread->context.gpr[2] = static_cast<std::uint32_t>(kErrorNotFound);
                make_ready(*thread);
            }
        }
        for (const PipeWaiter& waiter : pipe->receivers) {
            if (Thread* thread = find_thread(waiter.uid); thread != nullptr) {
                thread->context.gpr[2] = static_cast<std::uint32_t>(kErrorNotFound);
                make_ready(*thread);
            }
        }
        msg_pipes_.erase(std::remove_if(msg_pipes_.begin(), msg_pipes_.end(),
                                        [uid](const MsgPipe& entry) { return entry.uid == uid; }),
                         msg_pipes_.end());
        return true;
    }

    std::int32_t PspKernel::pipe_send(std::uint32_t uid, std::uint32_t address, std::uint32_t size, bool block) {
        MsgPipe* pipe = find_msg_pipe(uid);
        if (pipe == nullptr) return kErrorNotFound;
        if (size == 0 || size > pipe->capacity) return kErrorInvalidArgument;

        if (pipe->used + size > pipe->capacity) {
            if (!block) return kErrorWouldBlock;
            pipe->senders.push_back(PipeWaiter{current_, address, size});
            block_current(WaitKind::MsgPipeSend, uid, 0);
            return 0;
        }

        std::vector<std::uint8_t> message(size);
        if (!read_guest(address, message.data(), size)) return kErrorInvalidArgument;
        pipe->messages.push_back(std::move(message));
        pipe->used += size;
        pipe_service_receivers(*pipe);
        return 0;
    }

    std::int32_t PspKernel::pipe_receive(std::uint32_t uid, std::uint32_t address, std::uint32_t size, bool block) {
        MsgPipe* pipe = find_msg_pipe(uid);
        if (pipe == nullptr) return kErrorNotFound;
        if (size == 0) return kErrorInvalidArgument;

        if (pipe->messages.empty()) {
            if (!block) return kErrorWouldBlock;
            pipe->receivers.push_back(PipeWaiter{current_, address, size});
            block_current(WaitKind::MsgPipeReceive, uid, 0);
            return 0;
        }

        const std::vector<std::uint8_t>& message = pipe->messages.front();
        if (message.size() > size) return kErrorInvalidArgument;
        if (!write_guest(address, message.data(), static_cast<std::uint32_t>(message.size()))) {
            return kErrorInvalidArgument;
        }
        const std::int32_t delivered = static_cast<std::int32_t>(message.size());
        pipe->used -= static_cast<std::uint32_t>(message.size());
        pipe->messages.erase(pipe->messages.begin());
        pipe_service_senders(*pipe);
        return delivered;
    }

    void PspKernel::pipe_service_receivers(MsgPipe& pipe) {
        while (!pipe.messages.empty() && !pipe.receivers.empty()) {
            const PipeWaiter waiter = pipe.receivers.front();
            const std::vector<std::uint8_t>& message = pipe.messages.front();
            // A waiting receiver whose buffer cannot hold the message is completed
            // with an error rather than being left blocked on data it can never take.
            const bool fits = message.size() <= waiter.size;
            const bool stored = fits && write_guest(waiter.address, message.data(),
                                                    static_cast<std::uint32_t>(message.size()));
            pipe.receivers.erase(pipe.receivers.begin());
            if (Thread* thread = find_thread(waiter.uid); thread != nullptr) {
                thread->context.gpr[2] = !fits ? static_cast<std::uint32_t>(kErrorInvalidArgument)
                                               : (stored ? static_cast<std::uint32_t>(message.size())
                                                         : static_cast<std::uint32_t>(kErrorInvalidArgument));
                make_ready(*thread);
            }
            if (!fits) continue;
            pipe.used -= static_cast<std::uint32_t>(message.size());
            pipe.messages.erase(pipe.messages.begin());
        }
    }

    void PspKernel::pipe_service_senders(MsgPipe& pipe) {
        while (!pipe.senders.empty()) {
            const PipeWaiter waiter = pipe.senders.front();
            if (pipe.used + waiter.size > pipe.capacity) return;
            std::vector<std::uint8_t> message(waiter.size);
            const bool readable = read_guest(waiter.address, message.data(), waiter.size);
            pipe.senders.erase(pipe.senders.begin());
            if (!readable) {
                if (Thread* thread = find_thread(waiter.uid); thread != nullptr) {
                    thread->context.gpr[2] = static_cast<std::uint32_t>(kErrorInvalidArgument);
                    make_ready(*thread);
                }
                continue;
            }
            pipe.messages.push_back(std::move(message));
            pipe.used += waiter.size;
            if (Thread* thread = find_thread(waiter.uid); thread != nullptr) {
                thread->context.gpr[2] = 0u;
                make_ready(*thread);
            }
        }
    }


LoadedModule* PspKernel::find_module(std::uint32_t uid) {
    for (auto& module : modules_) {
        if (module.uid == uid) return &module;
    }
    return nullptr;
}


    // ---- guest calls, callbacks and alarms ------------------------------------

    std::uint32_t PspKernel::create_callback(const std::string& name, std::uint32_t function,
                                            std::uint32_t argument) {
        if (function == 0u) return 0;
        Callback callback{};
        callback.uid = next_uid_++;
        callback.name = name;
        callback.function = function;
        callback.argument = argument;
        callbacks_.push_back(callback);
        return callbacks_.back().uid;
    }

    Callback* PspKernel::find_callback(std::uint32_t uid) {
        for (auto& callback : callbacks_) {
            if (callback.uid == uid) return &callback;
        }
        return nullptr;
    }

    bool PspKernel::delete_callback(std::uint32_t uid) {
        const auto it = std::remove_if(callbacks_.begin(), callbacks_.end(),
                                       [uid](const Callback& entry) { return entry.uid == uid; });
        if (it == callbacks_.end()) return false;
        callbacks_.erase(it, callbacks_.end());
        return true;
    }

    std::uint32_t PspKernel::set_alarm(std::uint64_t clock_us, std::uint32_t handler,
                                       std::uint32_t argument) {
        if (handler == 0u) return 0;
        Alarm alarm{};
        alarm.uid = next_uid_++;
        alarm.handler = handler;
        alarm.argument = argument;
        alarm.due_us = clock_us;
        alarms_.push_back(alarm);
        return alarms_.back().uid;
    }

    bool PspKernel::cancel_alarm(std::uint32_t uid) {
        for (auto& alarm : alarms_) {
            if (alarm.uid != uid) continue;
            alarms_.erase(std::remove_if(alarms_.begin(), alarms_.end(),
                                         [uid](const Alarm& entry) { return entry.uid == uid; }),
                          alarms_.end());
            return true;
        }
        return false;
    }

    void PspKernel::queue_call(std::uint32_t function, std::uint32_t a0, std::uint32_t a1, std::uint32_t a2) {
        if (function == 0u) return;
        pending_calls_.push_back(GuestCall{function, a0, a1, a2});
    }

    bool PspKernel::pop_pending_call(GuestCall& call) {
        if (pending_calls_.empty()) return false;
        call = pending_calls_.front();
        pending_calls_.erase(pending_calls_.begin());
        return true;
    }

    void PspKernel::push_call_frame(const std::array<std::uint32_t, 32>& gpr, std::uint32_t pc,
                                    std::uint32_t next_pc) {
        CallFrame frame{};
        frame.gpr = gpr;
        frame.pc = pc;
        frame.next_pc = next_pc;
        call_frames_.push_back(frame);
    }

    bool PspKernel::pop_call_frame(CallFrame& frame) {
        if (call_frames_.empty()) return false;
        frame = call_frames_.back();
        call_frames_.pop_back();
        return true;
    }

    void PspKernel::fire_due_alarms() {
        const std::uint64_t now = timer_.counter_wide();
        std::vector<Alarm> due;
        for (auto it = alarms_.begin(); it != alarms_.end();) {
            if (it->due_us > now) {
                ++it;
                continue;
            }
            due.push_back(*it);
            it = alarms_.erase(it);
        }
        // An alarm handler is queued, not called: the CPU enters it at the next
        // instruction boundary with a return frame, exactly like a callback.
        for (const Alarm& alarm : due) {
            queue_call(alarm.handler, alarm.argument, 0u, 0u);
        }
    }

    // ---- memory partition ------------------------------------------------------

void PspKernel::set_heap_region(std::uint32_t base, std::uint32_t size) {
    heap_base_ = base;
    heap_size_ = size;
    blocks_.clear();
    if (size != 0) blocks_.push_back(HeapBlock{base, size, false});
}

std::uint32_t PspKernel::allocate(std::uint32_t size, std::uint32_t alignment) {
    if (size == 0) return 0;
    if (alignment == 0) alignment = kHeapAlignment;
    if ((alignment & (alignment - 1u)) != 0u || alignment < kHeapAlignment) return 0;

    for (std::size_t index = 0; index < blocks_.size(); ++index) {
        HeapBlock& block = blocks_[index];
        if (block.used) continue;
        const std::uint32_t aligned = (block.address + alignment - 1u) & ~(alignment - 1u);
        const std::uint32_t padding = aligned - block.address;
        if (block.size < padding || block.size - padding < size) continue;

        const std::uint32_t leftover = block.size - padding - size;
        const std::uint32_t address = block.address + padding;
        block.address = address;
        block.size = size;
        block.used = true;
        if (leftover >= kHeapAlignment) {
            blocks_.insert(blocks_.begin() + static_cast<std::ptrdiff_t>(index) + 1,
                           HeapBlock{address + size, leftover, false});
        }
        return address;
    }
    return 0;
}

bool PspKernel::release(std::uint32_t address) {
    for (std::size_t index = 0; index < blocks_.size(); ++index) {
        if (blocks_[index].address != address || !blocks_[index].used) continue;
        blocks_[index].used = false;
        // Coalesce with the following neighbour, then with the previous one.
        if (index + 1u < blocks_.size() && !blocks_[index + 1u].used &&
            blocks_[index].address + blocks_[index].size == blocks_[index + 1u].address) {
            blocks_[index].size += blocks_[index + 1u].size;
            blocks_.erase(blocks_.begin() + static_cast<std::ptrdiff_t>(index) + 1);
        }
        if (index > 0 && !blocks_[index - 1u].used &&
            blocks_[index - 1u].address + blocks_[index - 1u].size == blocks_[index].address) {
            blocks_[index - 1u].size += blocks_[index].size;
            blocks_.erase(blocks_.begin() + static_cast<std::ptrdiff_t>(index));
        }
        return true;
    }
    return false;
}

std::uint32_t PspKernel::free_heap_bytes() const noexcept {
    std::uint32_t total = 0;
    for (const auto& block : blocks_) {
        if (!block.used) total += block.size;
    }
    return total;
}

// ---- modules ---------------------------------------------------------------

std::uint32_t PspKernel::register_module(const std::string& name, std::uint32_t entry, std::uint32_t gp,
                                            std::uint32_t base_address, std::uint32_t image_size,
                                            std::uint16_t attribute) {
    if (entry == 0) return 0;
    LoadedModule module{};
    module.uid = next_uid_++;
    module.name = name;
    module.entry = entry;
    module.gp = gp;
    module.base_address = base_address;
    module.image_size = image_size;
    module.attribute = attribute;
    module.started = false;
    modules_.push_back(module);
    return modules_.back().uid;
}

bool PspKernel::start_module(std::uint32_t uid) {
    LoadedModule* module = find_module(uid);
    if (module == nullptr) return false;
    module->started = true;
    return true;
}

bool PspKernel::stop_module(std::uint32_t uid) {
    LoadedModule* module = find_module(uid);
    if (module == nullptr || !module->started) return false;
    module->started = false;
    return true;
}

bool PspKernel::unload_module(std::uint32_t uid) {
    const auto it = std::find_if(modules_.begin(), modules_.end(),
                                 [uid](const LoadedModule& module) { return module.uid == uid; });
    if (it == modules_.end() || it->started) return false;
    modules_.erase(it);
    return true;
}

// ---- display, memory access ------------------------------------------------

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

namespace {

// ScePspDateTime is six little-endian 16-bit fields plus a 32-bit microsecond.
void fill_datetime(std::uint8_t* out, std::int64_t unix_seconds) {
    std::time_t raw = static_cast<std::time_t>(unix_seconds);
    std::tm fields{};
    if (gmtime_r(&raw, &fields) == nullptr) std::memset(&fields, 0, sizeof(fields));
    const std::uint16_t parts[6] = {
        static_cast<std::uint16_t>(fields.tm_year + 1900),
        static_cast<std::uint16_t>(fields.tm_mon + 1),
        static_cast<std::uint16_t>(fields.tm_mday),
        static_cast<std::uint16_t>(fields.tm_hour),
        static_cast<std::uint16_t>(fields.tm_min),
        static_cast<std::uint16_t>(fields.tm_sec),
    };
    for (int i = 0; i < 6; ++i) {
        out[i * 2] = static_cast<std::uint8_t>(parts[i] & 0xFFu);
        out[i * 2 + 1] = static_cast<std::uint8_t>(parts[i] >> 8);
    }
    std::memset(out + 12, 0, 4); // microseconds
}

} // namespace

bool PspKernel::write_io_stat(std::uint32_t address, const VfsStat& status) {
    // SceIoStat: st_mode, st_attr, st_size, then ctime/atime/mtime as 16-byte
    // datetimes and six private words, 88 bytes in total.
    std::array<std::uint8_t, 88> bytes{};
    const std::uint32_t mode = status.is_directory ? 0x11FFu : 0x21B6u;
    const std::uint32_t attr = status.is_directory ? 0x0010u : 0x0020u;
    bytes[0] = static_cast<std::uint8_t>(mode);
    bytes[1] = static_cast<std::uint8_t>(mode >> 8);
    bytes[2] = static_cast<std::uint8_t>(mode >> 16);
    bytes[3] = static_cast<std::uint8_t>(mode >> 24);
    bytes[4] = static_cast<std::uint8_t>(attr);
    bytes[5] = static_cast<std::uint8_t>(attr >> 8);
    for (int i = 0; i < 8; ++i) bytes[8 + i] = static_cast<std::uint8_t>(status.size >> (i * 8));
    fill_datetime(bytes.data() + 16, status.created_unix != 0 ? status.created_unix : status.modified_unix);
    fill_datetime(bytes.data() + 32, status.accessed_unix != 0 ? status.accessed_unix : status.modified_unix);
    fill_datetime(bytes.data() + 48, status.modified_unix);
    return write_guest(address, bytes.data(), static_cast<std::uint32_t>(bytes.size()));
}

bool PspKernel::write_io_dirent(std::uint32_t address, const VfsDirEntry& entry) {
    if (!write_io_stat(address, VfsStat{entry.is_directory, entry.size, entry.modified_unix,
                                        entry.modified_unix, entry.modified_unix})) {
        return false;
    }
    // d_name is a 256-byte NUL-terminated field; a name that would not fit is
    // truncated rather than allowed to run into d_private.
    std::array<std::uint8_t, 260> tail{};
    const std::size_t length = entry.name.size() < 255u ? entry.name.size() : 255u;
    std::memcpy(tail.data(), entry.name.data(), length);
    return write_guest(address + 88u, tail.data(), static_cast<std::uint32_t>(tail.size()));
}

bool PspKernel::read_guest(std::uint32_t address, std::uint8_t* buffer, std::uint32_t count) const {
    for (std::uint32_t index = 0; index < count; ++index) {
        std::uint8_t value = 0;
        if (!memory_.read_u8(address + index, value)) return false;
        buffer[index] = value;
    }
    return true;
}

bool PspKernel::write_guest(std::uint32_t address, const std::uint8_t* buffer, std::uint32_t count) {
    for (std::uint32_t index = 0; index < count; ++index) {
        if (!memory_.write_u8(address + index, buffer[index])) return false;
    }
    return true;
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

// ---- HLE service table -----------------------------------------------------

HleResult PspKernel::syscall(std::uint32_t number, const std::array<std::uint32_t, 4>& arguments) {
    const std::uint32_t a0 = arguments[0];
    const std::uint32_t a1 = arguments[1];
    const std::uint32_t a2 = arguments[2];
    const std::uint32_t a3 = arguments[3];

    switch (number) {
    case kVrSyscallDelayThread: {
        block_current(WaitKind::Delay, 0, a0);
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
        if (entry == 0u) return {kErrorInvalidArgument, true};
        return {static_cast<std::int32_t>(create_thread(name, entry, 0u, priority, a3)), true};
    }
    case kVrSyscallStartThread: {
        const std::uint32_t uid = a0;
        if (!start_thread(uid)) return {kErrorNotFound, true};
        // A started thread that outranks the caller takes the CPU at this
        // scheduling point rather than waiting for the caller to block.
        preempt();
        return {0, true};
    }
    case kVrSyscallDeleteThread: {
        const std::uint32_t uid = a0 == 0u ? current_ : a0;
        return {delete_thread(uid) ? 0 : kErrorNotFound, true};
    }
    case kVrSyscallSleepThread: {
        block_current(WaitKind::Sleep, 0, 0);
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

    // ---- file I/O ----------------------------------------------------------
    case kVrSyscallIoOpen: {
        const std::string path = read_c_string(a0);
        if (path.empty()) return {kErrorInvalidArgument, true};
        return {vfs_.open(path, a1), true};
    }
    case kVrSyscallIoClose:
        return {vfs_.close(static_cast<std::int32_t>(a0)), true};
    case kVrSyscallIoRead: {
        if (a2 == 0u) return {0, true};
        std::vector<std::uint8_t> buffer(a2);
        const std::int32_t got = vfs_.read(static_cast<std::int32_t>(a0), buffer.data(), a2);
        if (got < 0) return {got, true};
        if (!write_guest(a1, buffer.data(), static_cast<std::uint32_t>(got))) return {kErrorInvalidArgument, true};
        return {got, true};
    }
    case kVrSyscallIoWrite: {
        if (a2 == 0u) return {0, true};
        std::vector<std::uint8_t> buffer(a2);
        if (!read_guest(a1, buffer.data(), a2)) return {kErrorInvalidArgument, true};
        return {vfs_.write(static_cast<std::int32_t>(a0), buffer.data(), a2), true};
    }
    case kVrSyscallIoSeek:
        return {vfs_.seek(static_cast<std::int32_t>(a0), static_cast<std::int32_t>(a1), a2), true};
    case kVrSyscallIoDopen: {
        const std::string path = read_c_string(a0);
        if (path.empty()) return {kErrorInvalidArgument, true};
        return {vfs_.dopen(path), true};
    }
    case kVrSyscallIoDread: {
        VfsDirEntry entry{};
        const std::int32_t got = vfs_.dread(static_cast<std::int32_t>(a0), entry);
        if (got <= 0) return {got, true};
        if (!write_io_dirent(a1, entry)) return {kErrorInvalidArgument, true};
        return {got, true};
    }
    case kVrSyscallIoDclose:
        return {vfs_.dclose(static_cast<std::int32_t>(a0)), true};
    case kVrSyscallIoGetstat: {
        const std::string path = read_c_string(a0);
        if (path.empty()) return {kErrorInvalidArgument, true};
        VfsStat status{};
        const std::int32_t got = vfs_.getstat(path, status);
        if (got < 0) return {got, true};
        if (!write_io_stat(a1, status)) return {kErrorInvalidArgument, true};
        return {0, true};
    }

    // ---- memory ------------------------------------------------------------
    case kVrSyscallAllocMemory: {
        const std::uint32_t address = allocate(a0, a1);
        return {address == 0 ? kErrorOutOfMemory : static_cast<std::int32_t>(address), true};
    }
    case kVrSyscallFreeMemory:
        return {release(a0) ? 0 : kErrorInvalidArgument, true};
    case kVrSyscallGetFreeMemorySize:
        return {static_cast<std::int32_t>(free_heap_bytes()), true};

    // ---- semaphores --------------------------------------------------------
    case kVrSyscallCreateSemaphore: {
        const std::uint32_t uid = create_semaphore(read_c_string(a0), static_cast<std::int32_t>(a1),
                                                   static_cast<std::int32_t>(a2));
        return {uid == 0 ? kErrorInvalidArgument : static_cast<std::int32_t>(uid), true};
    }
    case kVrSyscallWaitSemaphore: {
        Semaphore* semaphore = find_semaphore(a0);
        if (semaphore == nullptr) return {kErrorNotFound, true};
        if (semaphore->count > 0) {
            --semaphore->count;
            return {0, true};
        }
        semaphore->waiters.push_back(current_);
        block_current(WaitKind::Semaphore, a0, a1);
        return {0, true};
    }
    case kVrSyscallSignalSemaphore: {
        Semaphore* semaphore = find_semaphore(a0);
        if (semaphore == nullptr) return {kErrorNotFound, true};
        const std::int32_t count = a1 == 0u ? 1 : static_cast<std::int32_t>(a1);
        if (count < 0) return {kErrorInvalidArgument, true};
        for (std::int32_t step = 0; step < count; ++step) {
            if (!semaphore->waiters.empty()) {
                // The count passes straight to the waiter; it never lands in the
                // counter, so a max_count of 1 stays a gate rather than a leak.
                const std::uint32_t waiter = semaphore->waiters.front();
                semaphore->waiters.erase(semaphore->waiters.begin());
                if (Thread* thread = find_thread(waiter); thread != nullptr) make_ready(*thread);
            } else if (semaphore->count < semaphore->max_count) {
                ++semaphore->count;
            } else {
                return {kErrorWouldBlock, true};
            }
        }
        return {0, true};
    }
    case kVrSyscallDeleteSemaphore: {
        Semaphore* semaphore = find_semaphore(a0);
        if (semaphore == nullptr) return {kErrorNotFound, true};
        for (const std::uint32_t waiter : semaphore->waiters) {
            if (Thread* thread = find_thread(waiter); thread != nullptr) {
                thread->context.gpr[2] = static_cast<std::uint32_t>(kErrorNotFound);
                make_ready(*thread);
            }
        }
        semaphores_.erase(std::remove_if(semaphores_.begin(), semaphores_.end(),
                                         [a0](const Semaphore& entry) { return entry.uid == a0; }),
                          semaphores_.end());
        return {0, true};
    }

    // ---- mutexes -----------------------------------------------------------
    case kVrSyscallCreateMutex: {
        const std::uint32_t uid = create_mutex(read_c_string(a0));
        return {static_cast<std::int32_t>(uid), true};
    }
    case kVrSyscallLockMutex: {
        Mutex* mutex = find_mutex(a0);
        if (mutex == nullptr) return {kErrorNotFound, true};
        if (mutex->owner == 0) {
            mutex->owner = current_;
            return {0, true};
        }
        if (mutex->owner == current_) return {kErrorAlreadyExists, true};
        mutex->waiters.push_back(current_);
        block_current(WaitKind::Mutex, a0, a1);
        return {0, true};
    }
    case kVrSyscallUnlockMutex: {
        Mutex* mutex = find_mutex(a0);
        if (mutex == nullptr) return {kErrorNotFound, true};
        if (mutex->owner != current_) return {kErrorPermissionDenied, true};
        if (!mutex->waiters.empty()) {
            const std::uint32_t waiter = mutex->waiters.front();
            mutex->waiters.erase(mutex->waiters.begin());
            mutex->owner = waiter;
            if (Thread* thread = find_thread(waiter); thread != nullptr) make_ready(*thread);
            return {0, true};
        }
        mutex->owner = 0;
        return {0, true};
    }
    case kVrSyscallDeleteMutex: {
        Mutex* mutex = find_mutex(a0);
        if (mutex == nullptr) return {kErrorNotFound, true};
        if (mutex->owner != 0) return {kErrorWouldBlock, true};
        mutexes_.erase(std::remove_if(mutexes_.begin(), mutexes_.end(),
                                      [a0](const Mutex& entry) { return entry.uid == a0; }),
                       mutexes_.end());
        return {0, true};
    }

    // ---- event flags -------------------------------------------------------
    case kVrSyscallCreateEventFlag: {
        const std::uint32_t uid = create_event_flag(read_c_string(a0), a1);
        return {static_cast<std::int32_t>(uid), true};
    }
    case kVrSyscallSetEventFlag: {
        EventFlag* flag = find_event_flag(a0);
        if (flag == nullptr) return {kErrorNotFound, true};
        flag->bits |= a1;
        for (auto it = flag->waiters.begin(); it != flag->waiters.end();) {
            const bool satisfied = it->wait_for_all ? (flag->bits & it->mask) == it->mask
                                                    : (flag->bits & it->mask) != 0u;
            if (!satisfied) {
                ++it;
                continue;
            }
            if (it->clear_on_wake) flag->bits &= ~it->mask;
            if (Thread* thread = find_thread(it->uid); thread != nullptr) {
                thread->context.gpr[2] = 0u;
                make_ready(*thread);
            }
            it = flag->waiters.erase(it);
        }
        return {0, true};
    }
    case kVrSyscallClearEventFlag: {
        EventFlag* flag = find_event_flag(a0);
        if (flag == nullptr) return {kErrorNotFound, true};
        flag->bits &= ~a1;
        return {0, true};
    }
    case kVrSyscallWaitEventFlag: {
        EventFlag* flag = find_event_flag(a0);
        if (flag == nullptr) return {kErrorNotFound, true};
        const std::uint32_t mask = a1;
        const bool wait_for_all = a2 == 1u;
        const bool clear_on_wake = (a3 & kEventFlagClearBit) != 0u;
        const std::uint64_t timeout = a3 & kEventFlagTimeoutMask;
        if (mask == 0u) return {kErrorInvalidArgument, true};

        const bool satisfied = wait_for_all ? (flag->bits & mask) == mask : (flag->bits & mask) != 0u;
        if (satisfied) {
            if (clear_on_wake) flag->bits &= ~mask;
            return {0, true};
        }
        flag->waiters.push_back(EventWaiter{current_, mask, wait_for_all, clear_on_wake});
        block_current(WaitKind::EventFlag, a0, timeout);
        return {0, true};
    }
    case kVrSyscallDeleteEventFlag: {
        EventFlag* flag = find_event_flag(a0);
        if (flag == nullptr) return {kErrorNotFound, true};
        for (const auto& waiter : flag->waiters) {
            if (Thread* thread = find_thread(waiter.uid); thread != nullptr) {
                thread->context.gpr[2] = static_cast<std::uint32_t>(kErrorNotFound);
                make_ready(*thread);
            }
        }
        event_flags_.erase(std::remove_if(event_flags_.begin(), event_flags_.end(),
                                          [a0](const EventFlag& entry) { return entry.uid == a0; }),
                           event_flags_.end());
        return {0, true};
    }


        // ---- message pipes -----------------------------------------------------
        case kVrSyscallCreateMsgPipe: {
            const std::uint32_t uid = create_msg_pipe(read_c_string(a0), a1);
            return {uid == 0 ? kErrorInvalidArgument : static_cast<std::int32_t>(uid), true};
        }
        case kVrSyscallSendMsgPipe: {
            // Blocking unless the caller asks for a poll, which is the only distinction
            // vR models; the priority field of the real call has no meaning here.
            const bool poll = (a3 & 1u) != 0u;
            return {pipe_send(a0, a1, a2, !poll), true};
        }
        case kVrSyscallReceiveMsgPipe: {
            const bool poll = (a3 & 1u) != 0u;
            return {pipe_receive(a0, a1, a2, !poll), true};
        }
        case kVrSyscallDeleteMsgPipe:
            return {delete_msg_pipe(a0) ? 0 : kErrorNotFound, true};


        case kVrSyscallCreateCallback: {
            const std::uint32_t uid = create_callback(read_c_string(a0), a1, a2);
            return {uid == 0 ? kErrorInvalidArgument : static_cast<std::int32_t>(uid), true};
        }
        case kVrSyscallNotifyCallback: {
            Callback* callback = find_callback(a0);
            if (callback == nullptr) return {kErrorNotFound, true};
            // The notify argument overrides the creation argument, which is how SDK
            // code passes the event that fired.
            queue_call(callback->function, a1 != 0u ? a1 : callback->argument, 0u, 0u);
            return {0, true};
        }
        case kVrSyscallDeleteCallback:
            return {delete_callback(a0) ? 0 : kErrorNotFound, true};
        case kVrSyscallSetAlarm: {
            const std::uint32_t uid = set_alarm(static_cast<std::uint64_t>(a0) + timer_.counter_wide(), a1, a2);
            return {uid == 0 ? kErrorInvalidArgument : static_cast<std::int32_t>(uid), true};
        }
        case kVrSyscallCancelAlarm:
            return {cancel_alarm(a0) ? 0 : kErrorNotFound, true};

        // ---- modules -----------------------------------------------------------
    case kVrSyscallLoadModule: {
        // The image is mapped by the loader; this records its lifecycle. a0 is the
        // name, a1 the entry point, a2 the module GP.
        const std::uint32_t uid = register_module(read_c_string(a0), a1, a2);
        return {uid == 0 ? kErrorInvalidArgument : static_cast<std::int32_t>(uid), true};
    }
    case kVrSyscallStartModule:
        return {start_module(a0) ? 0 : kErrorNotFound, true};
    case kVrSyscallStopModule:
        return {stop_module(a0) ? 0 : kErrorNotFound, true};
    case kVrSyscallUnloadModule:
        return {unload_module(a0) ? 0 : kErrorWouldBlock, true};


        case kVrSyscallQueryModuleInfo:
            return {query_module_info(a0, a1, a2) ? 0 : kErrorInvalidArgument, true};
        case kVrSyscallGetModuleIdList:
            return {static_cast<std::int32_t>(module_id_list(a1, a2)), true};
        case kVrSyscallGetModuleIdByAddress:
            return {static_cast<std::int32_t>(module_id_by_address(a0)), true};

        case kVrSyscallIoMkdir:
            return {vfs_.make_directory(read_c_string(a0)), true};
        case kVrSyscallIoRmdir:
            return {vfs_.remove_directory(read_c_string(a0)), true};
        case kVrSyscallIoRemove:
            return {vfs_.remove_file(read_c_string(a0)), true};
        case kVrSyscallIoRename:
            return {vfs_.rename(read_c_string(a0), read_c_string(a1)), true};
        case kVrSyscallIoDevctl: {
            // a1 is the command, a2 the output buffer and a3 its size. The
            // memory-stick free-space command answers with two words: free bytes,
            // then total bytes.
            constexpr std::uint32_t kDevctlMemstickFreeSpace = 0x02425818u;
            if (a1 != kDevctlMemstickFreeSpace) return {kErrorUnsupported, true};
            if (a3 < 8u) return {kErrorInvalidArgument, true};
                // The PSP ABI reports 32-bit byte counts; clamp rather than wrap
                // when the host filesystem is larger than 4 GiB.
                constexpr std::uint64_t kMaxReported = std::numeric_limits<std::uint32_t>::max();
                const std::uint32_t free_space = static_cast<std::uint32_t>(std::min(vfs_.free_bytes(), kMaxReported));
                const std::uint32_t total_space = static_cast<std::uint32_t>(std::min(vfs_.total_bytes(), kMaxReported));
            std::array<std::uint8_t, 8> out{};
            std::memcpy(out.data(), &free_space, 4);
            std::memcpy(out.data() + 4, &total_space, 4);
            return {write_guest(a2, out.data(), 8u) ? 0 : kErrorInvalidArgument, true};
        }
        case kVrSyscallIoIoctl:
            // Only commands vR can answer are accepted; anything else is reported
            // as unsupported rather than answered with a fabricated success.
            return {kErrorUnsupported, true};

        case kVrSyscallCreateVTimer:
            return {static_cast<std::int32_t>(create_vtimer(read_c_string(a0))), true};
        case kVrSyscallSetVTimerTime: {
            if (!set_vtimer(a0, a1)) return {kErrorNotFound, true};
            // a2 and a3 arm the delivery: a handler to call, or zero for none.
            if (VTimer* timer = find_vtimer(a0)) {
                timer->handler = a2;
                timer->argument = a3;
            }
            return {0, true};
        }
        case kVrSyscallStartVTimer:
            return {start_vtimer(a0) ? 0 : kErrorNotFound, true};
        case kVrSyscallStopVTimer:
            return {stop_vtimer(a0) ? 0 : kErrorNotFound, true};
        case kVrSyscallDeleteVTimer:
            return {delete_vtimer(a0) ? 0 : kErrorNotFound, true};

        case kVrSyscallRegisterSubIntrHandler:
            return {static_cast<std::int32_t>(register_sub_intr_handler(a0, a1, a2)), true};
        case kVrSyscallReleaseSubIntrHandler:
            return {release_sub_intr_handler(a0) ? 0 : kErrorNotFound, true};
        case kVrSyscallEnableSubIntrHandler:
            return {set_sub_intr_enabled(a0, true) ? 0 : kErrorNotFound, true};
        case kVrSyscallDisableSubIntrHandler:
            return {set_sub_intr_enabled(a0, false) ? 0 : kErrorNotFound, true};
        default:
            ++unimplemented_syscalls_;
        return {kErrorUnsupported, false};
    }
}


// ---- module queries ----------------------------------------------------------

bool PspKernel::query_module_info(std::uint32_t uid, std::uint32_t address, std::uint32_t size) {
    const LoadedModule* module = find_module(uid);
    if (module == nullptr) return false;
    if (size < kModuleInfoSize) return false;
    std::array<std::uint8_t, kModuleInfoSize> record{};
    const auto put32 = [&record](std::uint32_t offset, std::uint32_t value) {
        std::memcpy(record.data() + offset, &value, sizeof(value));
    };
    put32(0x00, kModuleInfoSize);
    record[0x04] = 1;  // one segment: the whole image
    put32(0x08, module->base_address);
    put32(0x18, module->image_size);
    put32(0x28, module->entry);
    put32(0x2C, module->gp);
    put32(0x30, module->base_address);
    put32(0x34, module->image_size);
    put32(0x38, 0);
    put32(0x3C, 0);
    std::memcpy(record.data() + 0x40, &module->attribute, sizeof(module->attribute));
    record[0x42] = module->version[0];
    record[0x43] = module->version[1];
    const std::size_t name_length = module->name.size() < 28 ? module->name.size() : 28;
    std::memcpy(record.data() + 0x44, module->name.data(), name_length);
    return write_guest(address, record.data(), kModuleInfoSize);
}

std::uint32_t PspKernel::module_id_list(std::uint32_t address, std::uint32_t capacity) {
    std::uint32_t written = 0;
    for (const LoadedModule& module : modules_) {
        if (written >= capacity) break;
        const std::uint32_t value = module.uid;
        if (!write_guest(address + written * 4u, reinterpret_cast<const std::uint8_t*>(&value), 4u)) break;
        ++written;
    }
    return written;
}

std::uint32_t PspKernel::module_id_by_address(std::uint32_t address) {
    for (const LoadedModule& module : modules_) {
        if (module.image_size == 0) continue;
        if (address >= module.base_address && address < module.base_address + module.image_size) return module.uid;
    }
    return 0;
}

// ---- virtual timers and sub-interrupt handlers -------------------------------

std::uint32_t PspKernel::create_vtimer(const std::string& name) {
    VTimer timer{};
    timer.uid = next_uid_++;
    timer.name = name;
    vt_timers_.push_back(timer);
    return vt_timers_.back().uid;
}

VTimer* PspKernel::find_vtimer(std::uint32_t uid) {
    for (VTimer& timer : vt_timers_) {
        if (timer.uid == uid) return &timer;
    }
    return nullptr;
}

bool PspKernel::set_vtimer(std::uint32_t uid, std::uint64_t microseconds) {
    VTimer* timer = find_vtimer(uid);
    if (timer == nullptr) return false;
    timer->period_us = microseconds;
    timer->remaining_us = microseconds;
    return true;
}

bool PspKernel::start_vtimer(std::uint32_t uid) {
    VTimer* timer = find_vtimer(uid);
    if (timer == nullptr || timer->period_us == 0) return false;
    if (!timer->running) timer->remaining_us = timer->period_us;
    timer->running = true;
    return true;
}

bool PspKernel::stop_vtimer(std::uint32_t uid) {
    VTimer* timer = find_vtimer(uid);
    if (timer == nullptr) return false;
    timer->running = false;
    return true;
}

bool PspKernel::delete_vtimer(std::uint32_t uid) {
    for (auto it = vt_timers_.begin(); it != vt_timers_.end(); ++it) {
        if (it->uid != uid) continue;
        vt_timers_.erase(it);
        return true;
    }
    return false;
}

void PspKernel::fire_due_vtimers(std::uint64_t elapsed_us) {
    if (elapsed_us == 0) return;
    for (VTimer& timer : vt_timers_) {
        if (!timer.running) continue;
        if (timer.remaining_us > elapsed_us) {
            timer.remaining_us -= elapsed_us;
            continue;
        }
        if (timer.handler != 0) {
            queue_call(timer.handler, timer.argument, 0, 0);
        } else if (timer.event_flag != 0) {
            if (EventFlag* flag = find_event_flag(timer.event_flag)) flag->bits |= timer.event_bits;
        }
        if (timer.period_us != 0) {
            timer.remaining_us = timer.period_us;
        } else {
            timer.running = false;
            timer.remaining_us = 0;
        }
    }
}

std::uint32_t PspKernel::register_sub_intr_handler(std::uint32_t interrupt, std::uint32_t function,
                                                   std::uint32_t argument) {
    if (function == 0) return 0;
    for (SubIntrHandler& handler : sub_intr_handlers_) {
        if (handler.interrupt != interrupt) continue;
        handler.function = function;
        handler.argument = argument;
        handler.enabled = true;
        return handler.uid;
    }
    SubIntrHandler handler{};
    handler.uid = next_uid_++;
    handler.interrupt = interrupt;
    handler.function = function;
    handler.argument = argument;
    sub_intr_handlers_.push_back(handler);
    return handler.uid;
}

bool PspKernel::release_sub_intr_handler(std::uint32_t interrupt) {
    for (auto it = sub_intr_handlers_.begin(); it != sub_intr_handlers_.end(); ++it) {
        if (it->interrupt != interrupt) continue;
        sub_intr_handlers_.erase(it);
        return true;
    }
    return false;
}

bool PspKernel::set_sub_intr_enabled(std::uint32_t interrupt, bool enabled) {
    for (SubIntrHandler& handler : sub_intr_handlers_) {
        if (handler.interrupt != interrupt) continue;
        handler.enabled = enabled;
        return true;
    }
    return false;
}

std::uint32_t PspKernel::raise_interrupt(std::uint32_t interrupt) {
    std::uint32_t queued = 0;
    for (const SubIntrHandler& handler : sub_intr_handlers_) {
        if (handler.interrupt != interrupt || !handler.enabled) continue;
        queue_call(handler.function, handler.argument, 0, 0);
        ++queued;
    }
    cop0_.set_pending_mask(cop0_.pending_mask() | (1u << (interrupt & 31u)));
    return queued;
}

} // namespace vr::psp
