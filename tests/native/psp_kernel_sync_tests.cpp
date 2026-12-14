#include <array>
#include <cstdint>
#include <iostream>
#include <string>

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
using vr::psp::PspKernel;
using vr::psp::ThreadState;
using vr::psp::VrSyscall;

HleResult call(PspKernel& kernel, VrSyscall number, std::uint32_t a0 = 0, std::uint32_t a1 = 0,
               std::uint32_t a2 = 0, std::uint32_t a3 = 0) {
    return kernel.syscall(static_cast<std::uint32_t>(number), std::array<std::uint32_t, 4>{a0, a1, a2, a3});
}

ThreadState state_of(PspKernel& kernel, std::uint32_t uid) {
    const auto* thread = kernel.find_thread(uid);
    return thread == nullptr ? ThreadState::Dead : thread->state;
}

std::uint32_t v0_of(PspKernel& kernel, std::uint32_t uid) {
    const auto* thread = kernel.find_thread(uid);
    return thread == nullptr ? 0u : thread->context.gpr[2];
}

} // namespace

int main() {
    using namespace vr::psp;

    PspMemory memory;
    Cop0 cop0;
    PspKernel kernel(memory, cop0);

    // A runs at the default priority, B outranks it, so B is what the scheduler
    // picks whenever both are ready.
    const std::uint32_t a = kernel.create_thread("A", PspMemory::kRamBase + 0x100u, 0u, 0x20, 0x1000u);
    const std::uint32_t b = kernel.create_thread("B", PspMemory::kRamBase + 0x200u, 0u, 0x10, 0x1000u);
    expect(a != 0 && b != 0 && a != b, "threads get distinct uids");

    expect(call(kernel, kVrSyscallStartThread, a).value == 0, "start A");
    expect(kernel.current_thread_id() == a, "A is scheduled first");
    expect(call(kernel, kVrSyscallStartThread, b).value == 0, "start B");
    expect(kernel.current_thread_id() == b, "starting a better-priority thread preempts");
    expect(state_of(kernel, a) == ThreadState::Ready, "A is ready after preemption");

    // ---- counting semaphore, hand-off, and delete-on-waiter ----------------
    const std::uint32_t sem = static_cast<std::uint32_t>(
        call(kernel, kVrSyscallCreateSemaphore, 0u, 2u, 3u).value);
    expect(sem != 0, "create semaphore");
    expect(kernel.semaphores().size() == 1u, "semaphore is registered");
    expect(kernel.semaphores().front().count == 2, "semaphore starts at the initial count");

    expect(call(kernel, kVrSyscallWaitSemaphore, sem).value == 0, "wait takes a count");
    expect(kernel.semaphores().front().count == 1, "count drops to one");
    expect(call(kernel, kVrSyscallWaitSemaphore, sem).value == 0, "wait takes the last count");
    expect(kernel.semaphores().front().count == 0, "count drops to zero");

    expect(call(kernel, kVrSyscallWaitSemaphore, sem).value == 0, "third wait reports success and blocks");
    expect(state_of(kernel, b) == ThreadState::Waiting, "B is waiting on the semaphore");
    expect(kernel.semaphores().front().waiters.size() == 1u, "B is queued");
    expect(kernel.current_thread_id() == a, "A takes the CPU while B waits");

    expect(call(kernel, kVrSyscallSignalSemaphore, sem).value == 0, "signal hands the count to the waiter");
    expect(kernel.semaphores().front().count == 0, "hand-off does not leave a count behind");
    expect(state_of(kernel, b) == ThreadState::Ready, "B is runnable again");

    // A blocks, so the better-priority waiter takes the CPU back.
    expect(call(kernel, kVrSyscallWaitSemaphore, sem).value == 0, "A waits on the empty semaphore");
    expect(kernel.current_thread_id() == b, "B is running after A blocks");
    expect(call(kernel, kVrSyscallSignalSemaphore, sem, 1u).value == 0, "B signals");
    expect(state_of(kernel, a) == ThreadState::Ready, "A is released by the signal");

    expect(call(kernel, kVrSyscallDeleteSemaphore, sem).value == 0, "delete semaphore");
    expect(kernel.semaphores().empty(), "semaphore table empties");
    expect(call(kernel, kVrSyscallWaitSemaphore, sem).value == kErrorNotFound, "wait on a deleted semaphore");

    // A counter at its maximum refuses further signals.
    const std::uint32_t full = static_cast<std::uint32_t>(call(kernel, kVrSyscallCreateSemaphore, 0u, 0u, 1u).value);
    expect(full != 0, "create a single-count semaphore");
    expect(call(kernel, kVrSyscallSignalSemaphore, full).value == 0, "signal fills the counter");
    expect(kernel.semaphores().front().count == 1, "counter is full");
    expect(call(kernel, kVrSyscallSignalSemaphore, full).value == kErrorWouldBlock,
           "signal past the maximum count is refused");
    expect(call(kernel, kVrSyscallDeleteSemaphore, full).value == 0, "delete the full semaphore");

    // ---- synchronisation wait timeout -------------------------------------
    {
        const std::uint32_t gate = static_cast<std::uint32_t>(call(kernel, kVrSyscallCreateSemaphore, 0u, 0u, 1u).value);
        // B is current; A is ready but has to wait for B to give up the CPU.
        expect(call(kernel, kVrSyscallWaitSemaphore, gate, 50u).value == 0, "B waits with a deadline");
        expect(state_of(kernel, b) == ThreadState::Waiting, "B is waiting");
        expect(kernel.current_thread_id() == a, "A runs while B waits");
        expect(call(kernel, kVrSyscallWaitSemaphore, gate).value == 0, "A waits without a deadline");
        expect(kernel.current_thread_id() == 0u, "no thread is runnable");

        kernel.advance(100u);
        expect(state_of(kernel, b) != ThreadState::Waiting, "B's deadline wakes it");
        expect(v0_of(kernel, b) == static_cast<std::uint32_t>(kErrorWaitTimeout), "timeout is reported through v0");
        expect(kernel.current_thread_id() == b, "the scheduler resumes B");
        expect(state_of(kernel, a) == ThreadState::Waiting, "A keeps waiting");

        expect(call(kernel, kVrSyscallDeleteSemaphore, gate).value == 0, "delete the gate");
        expect(state_of(kernel, a) == ThreadState::Ready, "deleting releases the waiter");
        expect(v0_of(kernel, a) == static_cast<std::uint32_t>(kErrorNotFound), "released waiter sees not-found");
    }

    // ---- mutex ownership and contended lock --------------------------------
    {
        // Entering here B is running and A is ready.
        const std::uint32_t mutex = static_cast<std::uint32_t>(call(kernel, kVrSyscallCreateMutex, 0u).value);
        expect(mutex != 0, "create mutex");
        expect(call(kernel, kVrSyscallLockMutex, mutex).value == 0, "B locks the mutex");
        expect(kernel.mutexes().front().owner == b, "B owns it");
        expect(call(kernel, kVrSyscallLockMutex, mutex).value == kErrorAlreadyExists, "relock by the owner is refused");
        expect(call(kernel, kVrSyscallUnlockMutex, mutex).value == 0, "B unlocks");
        expect(kernel.mutexes().front().owner == 0u, "mutex is free");

        // Hand the CPU to A and let it take ownership.
        expect(call(kernel, kVrSyscallDelayThread, 100u).value == 0, "B delays");
        expect(kernel.current_thread_id() == a, "A runs while B delays");
        expect(call(kernel, kVrSyscallLockMutex, mutex).value == 0, "A locks the mutex");
        expect(kernel.mutexes().front().owner == a, "A owns it");
        expect(call(kernel, kVrSyscallUnlockMutex, mutex).value == 0, "unlock by the owner is accepted");

        // Re-acquire it so the contended path has an owner to wait behind.
        expect(call(kernel, kVrSyscallLockMutex, mutex).value == 0, "A re-locks the mutex");
        expect(kernel.mutexes().front().owner == a, "A owns it again");

        kernel.advance(200u);
        expect(kernel.current_thread_id() == b, "B resumes after its delay");

        expect(call(kernel, kVrSyscallLockMutex, mutex, 50u).value == 0, "B blocks on the owned mutex");
        expect(state_of(kernel, b) == ThreadState::Waiting, "B waits for ownership");
        expect(kernel.mutexes().front().waiters.size() == 1u, "B is queued on the mutex");
        expect(kernel.current_thread_id() == a, "A keeps the CPU while owning the mutex");

        kernel.advance(100u);
        expect(state_of(kernel, b) == ThreadState::Running || state_of(kernel, b) == ThreadState::Ready,
               "the lock deadline wakes B");
        expect(v0_of(kernel, b) == static_cast<std::uint32_t>(kErrorWaitTimeout), "lock timeout reported");
        expect(kernel.mutexes().front().owner == a, "ownership did not leak to the timed-out waiter");
        expect(kernel.mutexes().front().waiters.empty(), "the timed-out waiter left the queue");

        expect(call(kernel, kVrSyscallDeleteMutex, mutex).value == kErrorWouldBlock, "owned mutex cannot be deleted");

        // B is running again; let A finish with the mutex.
        expect(call(kernel, kVrSyscallDelayThread, 100u).value == 0, "B delays again");
        expect(kernel.current_thread_id() == a, "A runs");
        expect(call(kernel, kVrSyscallUnlockMutex, mutex).value == 0, "A unlocks");
        expect(kernel.mutexes().front().owner == 0u, "mutex is free again");
        expect(call(kernel, kVrSyscallDeleteMutex, mutex).value == 0, "an unowned mutex deletes");
        expect(kernel.mutexes().empty(), "mutex table empties");
    }

    // ---- event flags -------------------------------------------------------
    {
        // A is running, B is parked on a delay.
        const std::uint32_t flag = static_cast<std::uint32_t>(call(kernel, kVrSyscallCreateEventFlag, 0u, 0u).value);
        expect(flag != 0, "create event flag");
        expect(call(kernel, kVrSyscallSetEventFlag, flag, 2u).value == 0, "set bit 1");
        expect(kernel.event_flags().front().bits == 2u, "bits updated");
        expect(call(kernel, kVrSyscallWaitEventFlag, flag, 2u, 0u, 0u).value == 0, "OR wait is satisfied immediately");
        expect(kernel.event_flags().front().bits == 2u, "a non-clearing wait leaves the bits");
        expect(call(kernel, kVrSyscallWaitEventFlag, flag, 2u, 0u, 0x80000000u).value == 0,
               "clear-on-wake wait is satisfied immediately");
        expect(kernel.event_flags().front().bits == 0u, "clear-on-wake cleared the bit");

        expect(call(kernel, kVrSyscallSetEventFlag, flag, 2u).value == 0, "set bit 1 again");
        expect(call(kernel, kVrSyscallWaitEventFlag, flag, 3u, 1u, 0u).value == 0, "AND wait blocks");
        expect(state_of(kernel, a) == ThreadState::Waiting, "A waits for every bit");
        expect(kernel.event_flags().front().waiters.size() == 1u, "A is queued on the flag");

        kernel.advance(200u);
        expect(kernel.current_thread_id() == b, "B resumes and runs");
        expect(call(kernel, kVrSyscallSetEventFlag, flag, 1u).value == 0, "B sets the last bit");
        expect(state_of(kernel, a) == ThreadState::Ready, "AND wait released when every bit arrived");
        expect(kernel.event_flags().front().waiters.empty(), "the released waiter left the queue");

        expect(call(kernel, kVrSyscallDelayThread, 100u).value == 0, "B delays so A can run");
        expect(kernel.current_thread_id() == a, "A runs");
        expect(call(kernel, kVrSyscallClearEventFlag, flag, 0xFFFFFFFFu).value == 0, "clear the flag");
        expect(kernel.event_flags().front().bits == 0u, "bits cleared");
        expect(call(kernel, kVrSyscallDeleteEventFlag, flag).value == 0, "delete the flag");
        expect(kernel.event_flags().empty(), "flag table empties");
    }

    // ---- user memory partition --------------------------------------------
    {
        const std::uint32_t base = PspMemory::kRamBase + 0x100000u;
        kernel.set_heap_region(base, 0x1000u);
        expect(kernel.free_heap_bytes() == 0x1000u, "the whole region starts free");

        const std::uint32_t first = static_cast<std::uint32_t>(call(kernel, kVrSyscallAllocMemory, 0x100u, 16u).value);
        expect(first == base, "first allocation lands at the region base");
        const std::uint32_t second = static_cast<std::uint32_t>(call(kernel, kVrSyscallAllocMemory, 0x100u, 16u).value);
        expect(second == base + 0x100u, "second allocation follows the first");
        expect(kernel.free_heap_bytes() == 0xE00u, "free space accounts for both");
        expect(kernel.heap_blocks() == 3u, "two used blocks and one free tail");

        expect(call(kernel, kVrSyscallFreeMemory, first).value == 0, "free the first block");
        expect(kernel.free_heap_bytes() == 0xF00u, "freeing restores the space");
        expect(kernel.heap_blocks() == 3u, "a free block cannot merge through a used one");
        expect(call(kernel, kVrSyscallFreeMemory, first).value == kErrorInvalidArgument, "double free is refused");

        expect(call(kernel, kVrSyscallFreeMemory, second).value == 0, "free the second block");
        expect(kernel.heap_blocks() == 1u, "all three blocks coalesce into one");
        expect(kernel.free_heap_bytes() == 0x1000u, "the region is whole again");

        const std::uint32_t big = static_cast<std::uint32_t>(call(kernel, kVrSyscallAllocMemory, 0x2000u, 16u).value);
        expect(big == static_cast<std::uint32_t>(kErrorOutOfMemory), "oversized allocation is refused");
        expect(static_cast<std::uint32_t>(call(kernel, kVrSyscallGetFreeMemorySize).value) == 0x1000u,
               "free size readable through HLE");
    }

    // ---- module registry ---------------------------------------------------
    {
        const std::uint32_t module = static_cast<std::uint32_t>(
            call(kernel, kVrSyscallLoadModule, 0u, PspMemory::kRamBase + 0x3000u, 0u).value);
        expect(module != 0, "register a module");
        expect(kernel.modules().size() == 1u, "module is tracked");
        expect(kernel.modules().front().started == false, "module starts stopped");
        expect(call(kernel, kVrSyscallUnloadModule, module).value == 0, "an idle module unloads");
        expect(kernel.modules().empty(), "module table empties");

        const std::uint32_t module2 = static_cast<std::uint32_t>(
            call(kernel, kVrSyscallLoadModule, 0u, PspMemory::kRamBase + 0x3000u, 0u).value);
        expect(call(kernel, kVrSyscallStartModule, module2).value == 0, "start the module");
        expect(kernel.modules().front().started, "module is running");
        expect(call(kernel, kVrSyscallUnloadModule, module2).value == kErrorWouldBlock, "a running module is not unloaded");
        expect(call(kernel, kVrSyscallStopModule, module2).value == 0, "stop the module");
        expect(call(kernel, kVrSyscallUnloadModule, module2).value == 0, "unload after stop");
        expect(call(kernel, kVrSyscallLoadModule, 0u, 0u, 0u).value == kErrorInvalidArgument, "module needs an entry");
    }

    // ---- thread context hand-off ------------------------------------------
    {
        ThreadContext context{};
        context.pc = 0x08001234u;
        context.gpr[3] = 0xDEADBEEFu;
        const std::uint32_t generation = kernel.context_generation();
        kernel.store_current_context(context);
        const Thread* current = kernel.current_thread();
        expect(current != nullptr && current->context.pc == 0x08001234u, "context is stored on the running thread");
        expect(current != nullptr && current->context.gpr[3] == 0xDEADBEEFu, "registers are stored");

        kernel.advance(0u);
        expect(kernel.context_generation() >= generation, "generation never goes backwards");
    }

    // ---- unknown service ---------------------------------------------------
    {
        const HleResult result = kernel.syscall(0xFFFFu, std::array<std::uint32_t, 4>{0u, 0u, 0u, 0u});
        expect(!result.implemented, "unknown service is reported as unimplemented");
        expect(result.value == kErrorUnsupported, "unknown service returns the unsupported code");
        expect(kernel.unimplemented_syscalls() == 1u, "unknown service is counted");
    }

    if (failures == 0) {
        std::cout << "psp_kernel_sync_tests: all checks passed\n";
        return 0;
    }
    std::cerr << "psp_kernel_sync_tests: " << failures << " failure(s)\n";
    return 1;
}
