// Closes the step-3 surface: PRX containers, module queries, virtual timers,
// sub-interrupt handlers, and the file-system namespace calls.
#include "psp_prx.h"

#include "cpu/psp_kernel.h"
#include "cpu/psp_syscalls.h"
#include "memory/psp_memory.h"

#include <array>
#include <cstdlib>
#include <iostream>
#include <span>
#include <vector>

using namespace vr::psp;

namespace {

int failures = 0;

void expect(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        ++failures;
    }
}

void put32(std::vector<std::uint8_t>& data, std::size_t offset, std::uint32_t value) {
    for (std::uint32_t i = 0; i < 4; ++i) data[offset + i] = static_cast<std::uint8_t>(value >> (i * 8u));
}

void put16(std::vector<std::uint8_t>& data, std::size_t offset, std::uint16_t value) {
    data[offset] = static_cast<std::uint8_t>(value);
    data[offset + 1] = static_cast<std::uint8_t>(value >> 8u);
}

// One loadable code segment at kRamBase, enough for the PRX path to exercise the
// real ELF loader rather than a mock.
std::vector<std::uint8_t> make_elf() {
    std::vector<std::uint8_t> image(152, 0);
    image[0] = 0x7F; image[1] = 'E'; image[2] = 'L'; image[3] = 'F';
    image[4] = 1; image[5] = 1; image[6] = 1;
    put16(image, 16, 0xFFA0);
    put16(image, 18, 8);
    put32(image, 20, 1);
    put32(image, 24, PspMemory::kRamBase);
    put32(image, 28, 52);
    put16(image, 40, 52);
    put16(image, 42, 32);
    put16(image, 44, 1);
    put32(image, 52, 1);
    put32(image, 56, 116);
    put32(image, 60, PspMemory::kRamBase);
    put32(image, 64, PspMemory::kRamBase);
    put32(image, 68, 16);
    put32(image, 72, 0x40);
    put32(image, 76, 5);
    put32(image, 80, 4);
    put32(image, 116, 0x03E00008u);
    return image;
}

std::vector<std::uint8_t> wrap_in_prx(const std::vector<std::uint8_t>& elf) {
    std::vector<std::uint8_t> image(0x30 + elf.size(), 0);
    put32(image, 0x00, PspPrxLoader::kPrxMagic);
    put32(image, 0x24, 0x30);
    put32(image, 0x28, static_cast<std::uint32_t>(elf.size()));
    put32(image, 0x2C, static_cast<std::uint32_t>(image.size()));
    for (std::size_t i = 0; i < elf.size(); ++i) image[0x30 + i] = elf[i];
    return image;
}

} // namespace

int main() {
    // --- PRX containers --------------------------------------------------------
    {
        PspMemory memory;
        PspPrxLoader loader;
        PspPrxResult result;

        const std::vector<std::uint8_t> prx = wrap_in_prx(make_elf());
        PspPrxHeader header{};
        expect(PspPrxLoader::parse_header(prx, header), "a ~PSP container parses");
        expect(header.elf_offset == 0x30 && header.elf_size == 152, "the header carries the ELF bounds");
        expect(!header.encrypted, "a plaintext payload is recognised as ELF");
        expect(loader.load(prx, memory, PspElfModuleOptions{}, {}, result) == PspPrxStatus::Ok,
               "a plaintext PRX loads");
        expect(result.module.entry_point == PspMemory::kRamBase, "the PRX entry point comes from its ELF");

        // A bare ELF is accepted by the same entry point.
        PspMemory bare_memory;
        PspPrxResult bare_result;
        expect(loader.load(make_elf(), bare_memory, PspElfModuleOptions{}, {}, bare_result) == PspPrxStatus::Ok,
               "a bare ELF loads through the PRX loader");

        // An encrypted payload is reported as such instead of as a corrupt image.
        std::vector<std::uint8_t> encrypted = prx;
        for (std::size_t i = 0; i < 16; ++i) encrypted[0x30 + i] = 0xAA;
        PspMemory encrypted_memory;
        PspPrxResult encrypted_result;
        expect(loader.load(encrypted, encrypted_memory, PspElfModuleOptions{}, {}, encrypted_result) ==
                   PspPrxStatus::EncryptedElf,
               "an encrypted PRX reports EncryptedElf");

        std::vector<std::uint8_t> truncated(0x20, 0);
        put32(truncated, 0, PspPrxLoader::kPrxMagic);
        PspMemory truncated_memory;
        PspPrxResult truncated_result;
        expect(loader.load(truncated, truncated_memory, PspElfModuleOptions{}, {}, truncated_result) ==
                   PspPrxStatus::Truncated,
               "a truncated header is refused");

        std::vector<std::uint8_t> foreign(0x40, 0);
        PspMemory foreign_memory;
        PspPrxResult foreign_result;
        expect(loader.load(foreign, foreign_memory, PspElfModuleOptions{}, {}, foreign_result) ==
                   PspPrxStatus::NotPrx,
               "a non-PRX image is refused");
    }

    // --- Module queries --------------------------------------------------------
    {
        PspMemory memory;
        Cop0 cop0;
        PspKernel kernel(memory, cop0);
        kernel.reset();

        const std::uint32_t uid = kernel.register_module("vectolith_mod", 0x08804000u, 0x08805000u,
                                                        0x08804000u, 0x2000u);
        expect(uid != 0, "a module registers");

        constexpr std::uint32_t kRecord = PspMemory::kRamBase + 0x8000u;
        const auto info_result = kernel.syscall(kVrSyscallQueryModuleInfo, {uid, kRecord, 0x60u});
        expect(info_result.value == 0, "QueryModuleInfo succeeds");
        std::uint32_t size_field = 0;
        std::uint32_t entry_field = 0;
        (void)memory.read_u32(kRecord, size_field);
        (void)memory.read_u32(kRecord + 0x28, entry_field);
        expect(size_field == PspKernel::kModuleInfoSize, "the record starts with its own size");
        expect(entry_field == 0x08804000u, "the record carries the entry point");
        std::array<std::uint8_t, 4> name_bytes{};
        for (std::uint32_t i = 0; i < 4; ++i) (void)memory.read_u8(kRecord + 0x44 + i, name_bytes[i]);
        expect(name_bytes[0] == 'v' && name_bytes[3] == 't', "the record carries the module name");

        const auto too_small = kernel.syscall(kVrSyscallQueryModuleInfo, {uid, kRecord, 0x20u});
        expect(too_small.value != 0, "a short record is refused rather than overrun");

        constexpr std::uint32_t kList = PspMemory::kRamBase + 0x8100u;
        const auto list_result = kernel.syscall(kVrSyscallGetModuleIdList, {0, kList, 4u});
        expect(list_result.value == 1, "GetModuleIdList reports one module");
        std::uint32_t listed = 0;
        (void)memory.read_u32(kList, listed);
        expect(listed == uid, "the listed id is the module's uid");

        const auto by_address = kernel.syscall(kVrSyscallGetModuleIdByAddress, {0x08804500u, 0, 0});
        expect(static_cast<std::uint32_t>(by_address.value) == uid, "an address inside the image maps to its module");
        const auto no_address = kernel.syscall(kVrSyscallGetModuleIdByAddress, {0x09000000u, 0, 0});
        expect(no_address.value == 0, "an address outside every image maps to nothing");
    }

    // --- Virtual timers --------------------------------------------------------
    {
        PspMemory memory;
        Cop0 cop0;
        PspKernel kernel(memory, cop0);
        kernel.reset();

        const std::uint32_t timer = kernel.create_vtimer("frame");
        expect(timer != 0, "a vtimer is created");
        expect(kernel.set_vtimer(timer, 1000u), "the vtimer takes a period");
        expect(kernel.syscall(kVrSyscallStartVTimer, {timer, 0, 0, 0}).value == 0, "the vtimer starts");

        kernel.advance(500u);
        expect(kernel.pending_call_count() == 0, "no handler fires before the period elapses");
        kernel.advance(600u);
        expect(kernel.pending_call_count() == 0, "a handler-less timer queues nothing");

        // A timer with a handler queues exactly one guest call per expiry.
        const std::uint32_t handler_timer = kernel.create_vtimer("handler");
        kernel.syscall(kVrSyscallSetVTimerTime, {handler_timer, 100u, 0x08801234u, 0x5A5Au});
        kernel.syscall(kVrSyscallStartVTimer, {handler_timer, 0, 0, 0});
        kernel.advance(150u);
        expect(kernel.pending_call_count() == 1, "an expiry queues the handler");
        GuestCall call{};
        expect(kernel.pop_pending_call(call), "the queued call is readable");
        expect(call.function == 0x08801234u && call.a0 == 0x5A5Au, "the handler gets its argument");

        kernel.advance(150u);
        expect(kernel.pending_call_count() == 1, "a repeating timer fires again");

        expect(kernel.syscall(kVrSyscallStopVTimer, {handler_timer, 0, 0, 0}).value == 0, "the timer stops");
        while (kernel.pop_pending_call(call)) {
        }
        kernel.advance(500u);
        expect(kernel.pending_call_count() == 0, "a stopped timer stops firing");
        expect(kernel.syscall(kVrSyscallDeleteVTimer, {handler_timer, 0, 0, 0}).value == 0, "the timer deletes");
        expect(kernel.syscall(kVrSyscallDeleteVTimer, {handler_timer, 0, 0, 0}).value != 0,
               "deleting it twice is an error, not a crash");
    }

    // --- Sub-interrupt handlers ------------------------------------------------
    {
        PspMemory memory;
        Cop0 cop0;
        PspKernel kernel(memory, cop0);
        kernel.reset();

        const std::uint32_t handled = kernel.syscall(kVrSyscallRegisterSubIntrHandler,
                                                     {5u, 0x08802000u, 0x77u, 0}).value;
        expect(handled != 0, "a sub-interrupt handler registers");
        expect(kernel.raise_interrupt(5) == 1, "raising the line queues its handler");
        GuestCall call{};
        expect(kernel.pop_pending_call(call), "the sub-interrupt call is readable");
        expect(call.function == 0x08802000u && call.a0 == 0x77u, "the handler receives its argument");

        expect(kernel.syscall(kVrSyscallDisableSubIntrHandler, {5u, 0, 0, 0}).value == 0, "the line disables");
        expect(kernel.raise_interrupt(5) == 0, "a disabled line queues nothing");
        expect(kernel.syscall(kVrSyscallEnableSubIntrHandler, {5u, 0, 0, 0}).value == 0, "the line enables again");
        expect(kernel.raise_interrupt(5) == 1, "the line fires once enabled");
        expect(kernel.syscall(kVrSyscallReleaseSubIntrHandler, {5u, 0, 0, 0}).value == 0, "the handler releases");
        expect(kernel.raise_interrupt(5) == 0, "a released line queues nothing");
    }

    // --- File-system namespace and devctl --------------------------------------
    {
        char pattern[] = "/tmp/vr_stage3_XXXXXX";
        const char* root = ::mkdtemp(pattern);
        expect(root != nullptr, "a scratch mount point exists");

        PspMemory memory;
        Cop0 cop0;
        PspKernel kernel(memory, cop0);
        kernel.reset();
        kernel.vfs().set_root(root);

        expect(kernel.vfs().make_directory("/data") == 0, "mkdir succeeds");
        VfsStat directory_status{};
        expect(kernel.vfs().getstat("/data", directory_status) == 0 && directory_status.is_directory,
               "the new directory stats as a directory");
        expect(kernel.vfs().make_directory("/data") != 0, "mkdir of an existing path fails");
        expect(kernel.vfs().rename("/data", "/moved") == 0, "rename succeeds");
        expect(kernel.vfs().getstat("/data", directory_status) != 0, "the old name is gone");
        expect(kernel.vfs().getstat("/moved", directory_status) == 0, "the new name is present");
        expect(kernel.vfs().remove_directory("/moved") == 0, "rmdir succeeds");
        expect(kernel.vfs().getstat("/moved", directory_status) != 0, "the directory is gone");

        const std::int32_t handle = kernel.vfs().open("/file.bin", static_cast<std::uint32_t>(VfsOpen::Write) |
                                                                    static_cast<std::uint32_t>(VfsOpen::Create));
        expect(handle > 0, "a file opens for writing");
        const std::uint8_t payload[4] = {1, 2, 3, 4};
        expect(kernel.vfs().write(handle, payload, 4) == 4, "the file takes bytes");
        (void)kernel.vfs().close(handle);
        expect(kernel.vfs().remove_file("/file.bin") == 0, "remove succeeds");
        expect(kernel.vfs().remove_file("/file.bin") != 0, "removing it twice fails");
        expect(kernel.vfs().free_bytes() > 0, "the mount reports free space");

        constexpr std::uint32_t kSpace = PspMemory::kRamBase + 0x9000u;
        const auto space = kernel.syscall(kVrSyscallIoDevctl, {0u, 0x02425818u, kSpace, 8u});
        expect(space.value == 0, "the memory-stick free-space command answers");
        std::uint32_t free_field = 0;
        std::uint32_t total_field = 0;
        (void)memory.read_u32(kSpace, free_field);
        (void)memory.read_u32(kSpace + 4, total_field);
        expect(free_field > 0 && total_field >= free_field, "free space fits inside the total");
        expect(kernel.syscall(kVrSyscallIoDevctl, {0u, 0x02425818u, kSpace, 4u}).value != 0,
               "a short output buffer is refused");
        expect(kernel.syscall(kVrSyscallIoDevctl, {0u, 0xDEADBEEFu, kSpace, 8u}).value != 0,
               "an unknown devctl command is reported, not faked");

        // The guest-side wrappers reach the same calls.
        constexpr std::uint32_t kPath = PspMemory::kRamBase + 0x9100u;
        expect(memory.write_bytes(kPath, reinterpret_cast<const std::uint8_t*>("/guest_dir\0"), 11),
               "the guest path string lands in memory");
        expect(kernel.syscall(kVrSyscallIoMkdir, {kPath, 0, 0, 0}).value == 0, "IoMkdir reaches the VFS");
        expect(kernel.syscall(kVrSyscallIoRmdir, {kPath, 0, 0, 0}).value == 0, "IoRmdir reaches the VFS");
    }

    if (failures == 0) {
        std::cout << "psp_stage3_tests: all checks passed\n";
        return 0;
    }
    std::cerr << "psp_stage3_tests: " << failures << " failure(s)\n";
    return 1;
}
