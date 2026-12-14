#pragma once

#include <array>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "../hw/psp_dmac.h"
#include "../io/psp_vfs.h"
#include "../memory/psp_memory.h"
#include "psp_cop0.h"
#include "psp_syscalls.h"
#include "psp_errors.h"
#include "psp_vfpu_decode.h"
#include "psp_timer.h"

namespace vr::psp {

enum class ThreadState : std::uint8_t {
    Dormant,
    Ready,
    Running,
    Waiting,
    Dead
};

// What a waiting thread is blocked on. A delay or sleep wakes with success; a
// synchronisation wait that reaches its deadline wakes with kErrorWaitTimeout.
enum class WaitKind : std::uint8_t {
    None,
    Delay,
    Sleep,
    Semaphore,
    Mutex,
    EventFlag,
    MsgPipeSend,
    MsgPipeReceive
};

    // A guest thread context: 32 GPRs, HI/LO, and the whole VFPU file with its
    // prefixes and condition flag. The Allegrex keeps the VFPU per thread, so a
    // switch has to carry it or two threads using vectors corrupt each other.
    struct ThreadContext {
        std::array<std::uint32_t, 32> gpr{};
        std::uint32_t pc{0};
        std::uint32_t hi{0};
        std::uint32_t lo{0};
        std::array<float, 128> vfpu_registers{};
        std::array<std::uint32_t, 16> vfpu_control{};
        bool vfpu_condition{false};
        VfpuSourcePrefix source_prefix{};
        VfpuDestPrefix dest_prefix{};
        bool source_prefix_active{false};
        bool dest_prefix_active{false};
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
    WaitKind wait_kind{WaitKind::None};
    std::uint32_t wait_object{0};
    // Absolute deadline on the kernel clock. Zero means "no deadline".
    std::uint64_t wait_deadline_us{0};
};

// A counting semaphore. Waiting threads are kept in arrival order and the signal
// that releases one hands its count straight over instead of bouncing through
// the counter, which is what makes max_count == 1 behave as a mutex-like gate.
struct Semaphore {
    std::uint32_t uid{0};
    std::string name;
    std::int32_t count{0};
    std::int32_t max_count{1};
    std::vector<std::uint32_t> waiters{};
};

// A non-recursive mutex: a thread that already owns it and locks again is told so
// rather than deadlocking against itself.
struct Mutex {
    std::uint32_t uid{0};
    std::string name;
    std::uint32_t owner{0};
    std::vector<std::uint32_t> waiters{};
};

// One blocked event-flag wait. The mask, mode and clear flag belong to the wait,
// not the object, so they are stored per waiter.
struct EventWaiter {
    std::uint32_t uid{0};
    std::uint32_t mask{0};
    bool wait_for_all{false};
    bool clear_on_wake{false};
};

// Event flag bits with OR/AND wait modes and an optional clear-on-wake.
struct EventFlag {
    std::uint32_t uid{0};
    std::string name;
    std::uint32_t bits{0};
    std::vector<EventWaiter> waiters{};
};

// One blocked pipe transfer. The buffer address and length belong to the wait, so a
// thread that blocks waiting for room is completed by whoever frees the room.
struct PipeWaiter {
    std::uint32_t uid{0};
    std::uint32_t address{0};
    std::uint32_t size{0};
};

// A message pipe: a byte-budgeted FIFO of whole messages. A send smaller than the
// free budget is accepted whole or not at all, and a receive delivers one message
// at a time, which is what the device does.
struct MsgPipe {
    std::uint32_t uid{0};
    std::string name;
    std::uint32_t capacity{0};
    std::uint32_t used{0};
    std::vector<std::vector<std::uint8_t>> messages{};
    std::vector<PipeWaiter> senders{};
    std::vector<PipeWaiter> receivers{};
};

// A guest function the kernel has to run on the current thread: a callback, or an
// alarm handler. vR queues it and the CPU enters it at the next instruction
// boundary, because a handler cannot run from inside a syscall.
struct GuestCall {
    std::uint32_t function{0};
    std::uint32_t a0{0};
    std::uint32_t a1{0};
    std::uint32_t a2{0};
};

// The interrupted state a guest call returns to.
struct CallFrame {
    std::array<std::uint32_t, 32> gpr{};
    std::uint32_t pc{0};
    std::uint32_t next_pc{0};
};

// A guest callback registered with sceKernelCreateCallback. The argument passed at
// notify time is what the handler receives, which is how most SDK code carries
// its own context.
struct Callback {
    std::uint32_t uid{0};
    std::string name;
    std::uint32_t function{0};
    std::uint32_t argument{0};
};

// A one-shot alarm: the handler runs once the clock passes the requested moment.
struct Alarm {
    std::uint32_t uid{0};
    std::uint32_t handler{0};
    std::uint32_t argument{0};
    std::uint64_t due_us{0};
    bool cancelled{false};
};

    // A virtual timer: a guest clock that fires a handler or sets event-flag bits
    // when it expires. Expiry is delivered from advance(), and a handler runs as a
    // guest call so it cannot appear in the middle of a syscall.
    struct VTimer {
        std::uint32_t uid{0};
        std::string name;
        bool running{false};
        std::uint64_t remaining_us{0};
        std::uint64_t period_us{0};
        std::uint32_t handler{0};
        std::uint32_t argument{0};
        std::uint32_t event_flag{0};
        std::uint32_t event_bits{0};
    };

    // A sub-interrupt handler. vR keeps the table and dispatches the enabled
    // entries for a raised line through the same guest-call path as callbacks.
    struct SubIntrHandler {
        std::uint32_t uid{0};
        std::uint32_t interrupt{0};
        std::uint32_t function{0};
        std::uint32_t argument{0};
        bool enabled{true};
    };

    struct LoadedModule {
        std::uint32_t uid{0};
        std::string name;
        std::uint32_t entry{0};
        std::uint32_t gp{0};
        std::uint32_t base_address{0};
        std::uint32_t image_size{0};
        std::uint16_t attribute{0};
        std::array<std::uint8_t, 2> version{0, 0};
        bool started{false};
    };

// Result of an HLE call. implemented is false for calls this core does not model,
// which the CPU turns into a documented error return so guest code can react.
struct HleResult {
    std::int32_t value{0};
    bool implemented{false};
};

// Kernel state: the emulated clock, COP0, the thread table, the synchronisation
// objects, the user memory partition, the module registry, the display state and
// the HLE service table. Graphics and audio remain with the GE; this owns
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
    [[nodiscard]] Vfs& vfs() noexcept { return vfs_; }
    [[nodiscard]] const Vfs& vfs() const noexcept { return vfs_; }

    // Advances the clock and wakes any thread whose delay expired. Interrupt lines
    // that fired are merged into COP0 and returned.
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
    [[nodiscard]] const std::vector<Thread>& threads() const noexcept { return threads_; }

    // Thread context hand-off. The CPU stores the outgoing context before it
    // dispatches a syscall, then reloads whenever the generations disagree.
    void store_current_context(const ThreadContext& context);
    [[nodiscard]] std::uint32_t context_generation() const noexcept { return context_generation_; }

    // Synchronisation objects.
    [[nodiscard]] std::uint32_t create_semaphore(const std::string& name, std::int32_t initial, std::int32_t max_count);
    [[nodiscard]] std::uint32_t create_mutex(const std::string& name);
    [[nodiscard]] std::uint32_t create_event_flag(const std::string& name, std::uint32_t bits);
    [[nodiscard]] const std::vector<Semaphore>& semaphores() const noexcept { return semaphores_; }
    [[nodiscard]] const std::vector<Mutex>& mutexes() const noexcept { return mutexes_; }
    [[nodiscard]] const std::vector<EventFlag>& event_flags() const noexcept { return event_flags_; }
    [[nodiscard]] std::uint32_t create_msg_pipe(const std::string& name, std::uint32_t capacity);
    [[nodiscard]] bool delete_msg_pipe(std::uint32_t uid);
    [[nodiscard]] const std::vector<MsgPipe>& msg_pipes() const noexcept { return msg_pipes_; }
    [[nodiscard]] std::uint32_t create_callback(const std::string& name, std::uint32_t function,
                                               std::uint32_t argument);
    bool delete_callback(std::uint32_t uid);
    [[nodiscard]] std::uint32_t set_alarm(std::uint64_t clock_us, std::uint32_t handler,
                                          std::uint32_t argument);
    bool cancel_alarm(std::uint32_t uid);
        // Virtual timers and sub-interrupt handlers.
        [[nodiscard]] std::uint32_t create_vtimer(const std::string& name);
        bool set_vtimer(std::uint32_t uid, std::uint64_t microseconds);
        bool start_vtimer(std::uint32_t uid);
        bool stop_vtimer(std::uint32_t uid);
        bool delete_vtimer(std::uint32_t uid);
        [[nodiscard]] const std::vector<VTimer>& vt_timers() const noexcept { return vt_timers_; }
        [[nodiscard]] std::uint32_t register_sub_intr_handler(std::uint32_t interrupt, std::uint32_t function,
                                                             std::uint32_t argument);
        bool release_sub_intr_handler(std::uint32_t interrupt);
        bool set_sub_intr_enabled(std::uint32_t interrupt, bool enabled);
        // Queues the enabled handlers for one interrupt line, as the interrupt
        // controller does when the source asserts.
        std::uint32_t raise_interrupt(std::uint32_t interrupt);
        [[nodiscard]] const std::vector<SubIntrHandler>& sub_intr_handlers() const noexcept { return sub_intr_handlers_; }
        [[nodiscard]] const std::vector<Callback>& callbacks() const noexcept { return callbacks_; }
    [[nodiscard]] const std::vector<Alarm>& alarms() const noexcept { return alarms_; }

    // Guest-call hand-off. The CPU asks for work at each instruction boundary, and
    // saves the interrupted registers on the kernel's frame stack so the call can
    // return into the code that was running.
    [[nodiscard]] bool has_pending_call() const noexcept { return !pending_calls_.empty(); }
    void queue_call(std::uint32_t function, std::uint32_t a0, std::uint32_t a1, std::uint32_t a2);
    bool pop_pending_call(GuestCall& call);
    void push_call_frame(const std::array<std::uint32_t, 32>& gpr, std::uint32_t pc, std::uint32_t next_pc);
    bool pop_call_frame(CallFrame& frame);
    [[nodiscard]] std::size_t pending_call_count() const noexcept { return pending_calls_.size(); }

    // User memory partition. First-fit over a free list with a 16-byte minimum
    // alignment; the address returned is the guest pointer.
    void set_heap_region(std::uint32_t base, std::uint32_t size);
    [[nodiscard]] std::uint32_t allocate(std::uint32_t size, std::uint32_t alignment);
    bool release(std::uint32_t address);
    [[nodiscard]] std::uint32_t free_heap_bytes() const noexcept;
    [[nodiscard]] std::uint32_t heap_blocks() const noexcept { return static_cast<std::uint32_t>(blocks_.size()); }

    // Module registry. Mapping and relocation are the loader's job; this tracks
    // lifecycle so a guest can start, stop and unload what it loaded.
        // vR's module info record, 0x60 bytes: size, nsegment+pad, 4 segment
        // addresses, 4 segment sizes, entry, gp, text address, text size, data size,
        // bss size, attribute, version[2], name[28]. It is vR's own layout, written
        // here and documented in the header rather than presented as a Sony constant.
        static constexpr std::uint32_t kModuleInfoSize = 0x60u;
        [[nodiscard]] std::uint32_t register_module(const std::string& name, std::uint32_t entry,
                                                    std::uint32_t gp, std::uint32_t base_address = 0,
                                                    std::uint32_t image_size = 0, std::uint16_t attribute = 0);
        // Fills a guest module-info record. Returns false when the guest asked for a
        // smaller record than vR defines, so a short buffer can never be overrun.
        [[nodiscard]] bool query_module_info(std::uint32_t uid, std::uint32_t address, std::uint32_t size);
        // Every live module id, in load order, up to capacity. Returns the count
        // written, so a guest that passes a small buffer still learns the total.
        [[nodiscard]] std::uint32_t module_id_list(std::uint32_t address, std::uint32_t capacity);
        [[nodiscard]] std::uint32_t module_id_by_address(std::uint32_t address);
    bool start_module(std::uint32_t uid);
    bool stop_module(std::uint32_t uid);
    bool unload_module(std::uint32_t uid);
    [[nodiscard]] const std::vector<LoadedModule>& modules() const noexcept { return modules_; }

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

    struct HeapBlock {
        std::uint32_t address{0};
        std::uint32_t size{0};
        bool used{false};
    };

    [[nodiscard]] std::string read_c_string(std::uint32_t address) const;
    // Guest-side SceIoStat and SceIoDirent, laid out exactly as the SDK declares
    // them: an 88-byte status record followed by the 0x120-byte dirent.
    [[nodiscard]] bool write_io_stat(std::uint32_t address, const VfsStat& status);
    [[nodiscard]] bool write_io_dirent(std::uint32_t address, const VfsDirEntry& entry);
    void wake_expired_threads();
        void fire_due_alarms();
        void fire_due_vtimers(std::uint64_t elapsed_us);
    void reschedule();
    void switch_to(Thread& thread);
    void preempt();
    void block_current(WaitKind kind, std::uint32_t object, std::uint64_t timeout_us);
    void make_ready(Thread& thread);
    [[nodiscard]] bool read_guest(std::uint32_t address, std::uint8_t* buffer, std::uint32_t count) const;
    [[nodiscard]] bool write_guest(std::uint32_t address, const std::uint8_t* buffer, std::uint32_t count);

    [[nodiscard]] Semaphore* find_semaphore(std::uint32_t uid);
    [[nodiscard]] Mutex* find_mutex(std::uint32_t uid);
    [[nodiscard]] EventFlag* find_event_flag(std::uint32_t uid);
    [[nodiscard]] MsgPipe* find_msg_pipe(std::uint32_t uid);
    [[nodiscard]] Callback* find_callback(std::uint32_t uid);
    // Moves bytes between the guest and a pipe, then completes whichever transfers
    // the change of free space made possible.
    [[nodiscard]] std::int32_t pipe_send(std::uint32_t uid, std::uint32_t address, std::uint32_t size, bool block);
    [[nodiscard]] std::int32_t pipe_receive(std::uint32_t uid, std::uint32_t address, std::uint32_t size, bool block);
    void pipe_service_receivers(MsgPipe& pipe);
    void pipe_service_senders(MsgPipe& pipe);
        [[nodiscard]] LoadedModule* find_module(std::uint32_t uid);
        [[nodiscard]] VTimer* find_vtimer(std::uint32_t uid);

    PspMemory& memory_;
    Cop0& cop0_;
    PspTimer timer_;
    Dmac dmac_;
    Vfs vfs_;
    FrameBuffer frame_buffer_{};
    std::vector<Thread> threads_{};
    std::vector<Semaphore> semaphores_{};
    std::vector<Mutex> mutexes_{};
    std::vector<EventFlag> event_flags_{};
    std::vector<MsgPipe> msg_pipes_{};
    std::vector<Callback> callbacks_{};
        std::vector<Alarm> alarms_{};
        std::vector<VTimer> vt_timers_{};
        std::vector<SubIntrHandler> sub_intr_handlers_{};
    std::vector<GuestCall> pending_calls_{};
    std::vector<CallFrame> call_frames_{};
    std::vector<LoadedModule> modules_{};
    std::vector<HeapBlock> blocks_{};
    std::uint32_t heap_base_{0};
    std::uint32_t heap_size_{0};
    std::uint32_t context_generation_{0};
    std::uint32_t current_{0};
    std::uint32_t next_uid_{1};
    bool exit_requested_{false};
    std::uint32_t unimplemented_syscalls_{0};
};

} // namespace vr::psp
