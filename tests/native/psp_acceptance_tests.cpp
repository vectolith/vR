// Step 3 acceptance test: a hand-assembled guest program spawns a thread, the
// thread reads a file out of the virtual file system, and the main thread waits on
// a semaphore it releases. Nothing here calls the kernel directly except setup:
// every step after cpu.reset() happens through syscall instructions, so the whole
// path (decode, HLE dispatch, context switch, VFS) is exercised.
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <string>
#include <vector>

#include "mips_cpu.h"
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

// ---- tiny MIPS encoders ----------------------------------------------------
std::uint32_t lui(int rt, std::uint32_t address) {
    return 0x3C000000u | (static_cast<std::uint32_t>(rt) << 16) | ((address >> 16u) & 0xFFFFu);
}
std::uint32_t ori(int rt, int rs, std::uint32_t immediate) {
    return 0x34000000u | (static_cast<std::uint32_t>(rs) << 21) | (static_cast<std::uint32_t>(rt) << 16) |
           (immediate & 0xFFFFu);
}
std::uint32_t addiu(int rt, int rs, std::int16_t immediate) {
    return 0x24000000u | (static_cast<std::uint32_t>(rs) << 21) | (static_cast<std::uint32_t>(rt) << 16) |
           static_cast<std::uint16_t>(immediate);
}
std::uint32_t addu(int rd, int rs, int rt) {
    return (static_cast<std::uint32_t>(rs) << 21) | (static_cast<std::uint32_t>(rt) << 16) |
           (static_cast<std::uint32_t>(rd) << 11) | 0x21u;
}
std::uint32_t sw(int rt, int rs, std::int16_t offset) {
    return 0xAC000000u | (static_cast<std::uint32_t>(rs) << 21) | (static_cast<std::uint32_t>(rt) << 16) |
           static_cast<std::uint16_t>(offset);
}
std::uint32_t lw(int rt, int rs, std::int16_t offset) {
    return 0x8C000000u | (static_cast<std::uint32_t>(rs) << 21) | (static_cast<std::uint32_t>(rt) << 16) |
           static_cast<std::uint16_t>(offset);
}
std::uint32_t syscall() { return 0x0000000Cu; }
std::uint32_t nop() { return 0x00000000u; }

std::string make_root() {
    char pattern[] = "/tmp/vr_accept_XXXXXX";
    const char* made = ::mkdtemp(pattern);
    if (made == nullptr) {
        std::cerr << "mkdtemp failed\n";
        std::exit(1);
    }
    return std::string(made);
}

void write_host_file(const std::string& path, const std::string& contents) {
    std::FILE* file = std::fopen(path.c_str(), "wb");
    if (file == nullptr) {
        std::cerr << "fopen failed for " << path << "\n";
        std::exit(1);
    }
    std::fwrite(contents.data(), 1, contents.size(), file);
    std::fclose(file);
}

} // namespace

int main() {
    using namespace vr::psp;

    const std::string file_contents = "hello vr";
    const std::string root = make_root();
    write_host_file(root + "/data.txt", file_contents);

    PspMemory memory;
    MipsCpu cpu(memory);
    PspKernel kernel(memory, cpu.cop0());
    cpu.attach_kernel(&kernel);
    kernel.vfs().set_root(root);

    const std::uint32_t code = PspMemory::kRamBase + 0x100u;
    const std::uint32_t main_entry = code;
    const std::uint32_t worker_entry = code + 0x200u;
    const std::uint32_t name_slot = code + 0x400u;
    const std::uint32_t semaphore_slot = code + 0x420u;
    const std::uint32_t path_slot = code + 0x440u;
    const std::uint32_t buffer = code + 0x500u;

    // ---- strings -----------------------------------------------------------
    const std::string worker_name = "worker";
    for (std::size_t i = 0; i < worker_name.size(); ++i) {
        expect(memory.write_u8(name_slot + static_cast<std::uint32_t>(i),
                               static_cast<std::uint8_t>(worker_name[i])),
               "write thread name");
    }
    expect(memory.write_u8(name_slot + static_cast<std::uint32_t>(worker_name.size()), 0u), "terminate name");

    const std::string guest_path = "/data.txt";
    for (std::size_t i = 0; i < guest_path.size(); ++i) {
        expect(memory.write_u8(path_slot + static_cast<std::uint32_t>(i),
                               static_cast<std::uint8_t>(guest_path[i])),
               "write guest path");
    }
    expect(memory.write_u8(path_slot + static_cast<std::uint32_t>(guest_path.size()), 0u), "terminate path");

    // ---- main --------------------------------------------------------------
    const std::vector<std::uint32_t> main_program = {
        lui(4, name_slot),      // a0 = semaphore name
        ori(4, 4, name_slot),
        addiu(5, 0, 0),         // a1 = initial count 0
        addiu(6, 0, 1),         // a2 = max count 1
        ori(2, 0, 22),          // v0 = CreateSemaphore
        syscall(),
        addu(17, 2, 0),         // s1 = semaphore uid
        lui(8, semaphore_slot), // t0 = semaphore slot
        ori(8, 8, semaphore_slot),
        sw(17, 8, 0),           // publish the uid for the worker
        lui(4, name_slot),      // a0 = thread name
        ori(4, 4, name_slot),
        lui(5, worker_entry),   // a1 = entry
        ori(5, 5, worker_entry),
        addiu(6, 0, 0x10),      // a2 = priority 16 (outranks main)
        addiu(7, 0, 0x400),     // a3 = stack size
        ori(2, 0, 6),           // v0 = CreateThread
        syscall(),
        addu(16, 2, 0),         // s0 = thread uid
        addu(4, 16, 0),         // a0 = uid
        ori(2, 0, 7),           // v0 = StartThread
        syscall(),
        addu(4, 17, 0),         // a0 = semaphore uid
        addiu(5, 0, 0),         // a1 = wait forever
        ori(2, 0, 23),          // v0 = WaitSemaphore
        syscall(),
        ori(2, 0, 4),           // v0 = ExitThread
        syscall(),
        nop(),
    };

    // ---- worker ------------------------------------------------------------
    const std::vector<std::uint32_t> worker_program = {
        lui(4, path_slot),      // a0 = path
        ori(4, 4, path_slot),
        addiu(5, 0, 1),         // a1 = read
        ori(2, 0, 14),          // v0 = IoOpen
        syscall(),
        addu(16, 2, 0),         // s0 = fd
        addu(4, 16, 0),         // a0 = fd
        lui(5, buffer),         // a1 = destination
        ori(5, 5, buffer),
        addiu(6, 0, 16),        // a2 = count
        ori(2, 0, 16),          // v0 = IoRead
        syscall(),
        addu(4, 16, 0),         // a0 = fd
        ori(2, 0, 15),          // v0 = IoClose
        syscall(),
        lui(8, semaphore_slot), // t0 = semaphore slot
        ori(8, 8, semaphore_slot),
        lw(4, 8, 0),            // a0 = semaphore uid
        addiu(5, 0, 1),         // a1 = one count
        ori(2, 0, 24),          // v0 = SignalSemaphore
        syscall(),
        ori(2, 0, 4),           // v0 = ExitThread
        syscall(),
    };

    expect(cpu.load_words(main_entry, main_program), "load main program");
    expect(cpu.load_words(worker_entry, worker_program), "load worker program");

    const std::uint32_t main_thread = kernel.create_thread("main", main_entry, 0u, 0x20, 0x1000u);
    expect(main_thread != 0, "create the main thread");
    expect(kernel.start_thread(main_thread), "start the main thread");
    cpu.reset(main_entry);

    // ---- run ---------------------------------------------------------------
    int steps = 0;
    CpuFault fault = CpuFault::None;
    while (kernel.current_thread() != nullptr && steps < 512) {
        fault = cpu.step();
        if (fault != CpuFault::None) break;
        ++steps;
    }

    expect(fault == CpuFault::None, "the guest ran without a CPU fault");
    expect(kernel.current_thread() == nullptr, "every thread finished");
    expect(kernel.thread_count() == 2u, "both threads are still in the table");
    expect(steps > 30, "the guest actually executed");

    // ---- what the guest produced -------------------------------------------
    std::string read_back;
    for (std::uint32_t index = 0; index < file_contents.size(); ++index) {
        std::uint8_t value = 0;
        expect(memory.read_u8(buffer + index, value), "read back the guest buffer");
        read_back.push_back(static_cast<char>(value));
    }
    expect(read_back == file_contents, "the worker read the file into guest memory");

    std::uint32_t published = 0;
    expect(memory.read_u32(semaphore_slot, published), "read the published semaphore uid");
    expect(published != 0, "main published the semaphore uid");

    expect(kernel.semaphores().size() == 1u, "one semaphore exists");
    expect(kernel.semaphores().front().count == 0, "the count was consumed by the wait");
    expect(kernel.semaphores().front().waiters.empty(), "no waiter was left behind");
    expect(kernel.vfs().open_handle_count() == 0u, "the worker closed its handle");

    std::remove((root + "/data.txt").c_str());
    std::remove(root.c_str());

    if (failures == 0) {
        std::cout << "psp_acceptance_tests: guest booted, spawned a thread and read a file ("
                  << steps << " instructions)\n";
        return 0;
    }
    std::cerr << "psp_acceptance_tests: " << failures << " failure(s)\n";
    return 1;
}
