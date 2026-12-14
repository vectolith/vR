// Directory enumeration and stat through the HLE layer, checked against the
// guest-side SceIoDirent/SceIoStat layout the SDK declares.
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <string>
#include <vector>

#include "mips_cpu.h"
#include "psp_errors.h"
#include "psp_kernel.h"
#include "psp_memory.h"
#include "psp_syscalls.h"

namespace {

int failures = 0;

void expect(bool condition, const std::string& name) {
    if (!condition) {
        ++failures;
        std::cerr << "FAIL: " << name << "\n";
    }
}

std::string make_root() {
    char pattern[] = "/tmp/vr_dir_XXXXXX";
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

std::uint32_t put_string(vr::psp::PspMemory& memory, std::uint32_t address, const std::string& text) {
    for (std::size_t i = 0; i < text.size(); ++i) {
        (void)memory.write_u8(address + static_cast<std::uint32_t>(i), static_cast<std::uint8_t>(text[i]));
    }
    (void)memory.write_u8(address + static_cast<std::uint32_t>(text.size()), 0u);
    return address + static_cast<std::uint32_t>(text.size()) + 1u;
}

std::string read_guest_string(vr::psp::PspMemory& memory, std::uint32_t address, std::uint32_t limit) {
    std::string out;
    for (std::uint32_t i = 0; i < limit; ++i) {
        std::uint8_t byte = 0;
        if (!memory.read_u8(address + i, byte) || byte == 0) break;
        out.push_back(static_cast<char>(byte));
    }
    return out;
}

} // namespace

int main() {
    using namespace vr::psp;

    const std::string root = make_root();
    write_host_file(root + "/beta.txt", "four");
    write_host_file(root + "/alpha.txt", "0123456789");

    PspMemory memory;
    Cop0 cop0{};
    PspKernel kernel(memory, cop0);
    kernel.reset();
    kernel.vfs().set_root(root);

    constexpr std::uint32_t path_slot = 0x08804000u;
    constexpr std::uint32_t dirent_slot = 0x08804100u;
    constexpr std::uint32_t stat_slot = 0x08804800u;
    put_string(memory, path_slot, "/");

    // sceIoDopen on the mounted root.
    const HleResult opened = kernel.syscall(kVrSyscallIoDopen, {path_slot, 0u, 0u, 0u});
    expect(opened.value > 0, "opening the root directory returns a handle");
    const std::int32_t directory = opened.value;

    // sceIoDread walks the entries in a stable order.
    std::vector<std::string> names;
    std::vector<std::uint64_t> sizes;
    for (int i = 0; i < 8; ++i) {
        const HleResult read = kernel.syscall(kVrSyscallIoDread,
                                              {static_cast<std::uint32_t>(directory), dirent_slot, 0u, 0u});
        if (read.value <= 0) break;
        names.push_back(read_guest_string(memory, dirent_slot + 88u, 256u));
        std::uint32_t size = 0;
        (void)memory.read_u32(dirent_slot + 8u, size);
        sizes.push_back(size);
        std::uint32_t mode = 0;
        (void)memory.read_u32(dirent_slot, mode);
        expect((mode & 0x2000u) != 0u, "a file entry carries the regular-file mode bit");
    }
    expect(names.size() == 2, "the directory lists both files");
    expect(names.size() == 2 && names[0] == "alpha.txt" && names[1] == "beta.txt",
           "entries come back sorted by name");
    expect(sizes.size() == 2 && sizes[0] == 10u && sizes[1] == 4u, "each dirent carries the file size");

    // Past the end the call reports zero, and the handle closes once.
    const HleResult done = kernel.syscall(kVrSyscallIoDread,
                                         {static_cast<std::uint32_t>(directory), dirent_slot, 0u, 0u});
    expect(done.value == 0, "the end of the directory reads as zero");
    expect(kernel.syscall(kVrSyscallIoDclose, {static_cast<std::uint32_t>(directory), 0u, 0u, 0u}).value == 0,
           "closing the directory succeeds");
    expect(kernel.syscall(kVrSyscallIoDclose, {static_cast<std::uint32_t>(directory), 0u, 0u, 0u}).value ==
               kErrorInvalidHandle,
           "closing it twice reports an invalid handle");

    // sceIoGetstat on a file and on the root.
    put_string(memory, path_slot, "/beta.txt");
    expect(kernel.syscall(kVrSyscallIoGetstat, {path_slot, stat_slot, 0u, 0u}).value == 0, "stat of a file succeeds");
    std::uint32_t mode = 0;
    std::uint32_t attr = 0;
    std::uint32_t size_low = 0;
    (void)memory.read_u32(stat_slot, mode);
    (void)memory.read_u32(stat_slot + 4u, attr);
    (void)memory.read_u32(stat_slot + 8u, size_low);
    expect((mode & 0x2000u) != 0u, "a file stat carries the regular-file mode bit");
    expect((attr & 0x0020u) != 0u, "a file stat carries the regular-file attribute");
    expect(size_low == 4u, "the stat reports the file size");
    std::uint16_t year = 0;
    (void)memory.read_u16(stat_slot + 48u, year);
    expect(year >= 2024u, "the modification time carries a real year");

    put_string(memory, path_slot, "/");
    expect(kernel.syscall(kVrSyscallIoGetstat, {path_slot, stat_slot, 0u, 0u}).value == 0, "stat of the root succeeds");
    (void)memory.read_u32(stat_slot, mode);
    expect((mode & 0x1000u) != 0u, "a directory stat carries the directory mode bit");

    put_string(memory, path_slot, "/missing.txt");
    expect(kernel.syscall(kVrSyscallIoGetstat, {path_slot, stat_slot, 0u, 0u}).value == kErrorNotFound,
           "a missing path reports not found");

    put_string(memory, path_slot, "/../etc");
    expect(kernel.syscall(kVrSyscallIoDopen, {path_slot, 0u, 0u, 0u}).value == kErrorPermissionDenied,
           "a path climbing out of the mount is refused");

    if (failures == 0) {
        std::printf("psp_io_dir_tests: ok\n");
        return 0;
    }
    std::cerr << "psp_io_dir_tests: " << failures << " failure(s)\n";
    return 1;
}
