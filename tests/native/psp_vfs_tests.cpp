#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <string>
#include <vector>

#include "psp_errors.h"
#include "psp_vfs.h"

namespace {

int failures = 0;

void expect(bool condition, const std::string& name) {
    if (!condition) {
        ++failures;
        std::cerr << "FAIL: " << name << "\n";
    }
}

std::string make_root() {
    char pattern[] = "/tmp/vr_vfs_XXXXXX";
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

std::string read_host_file(const std::string& path) {
    std::FILE* file = std::fopen(path.c_str(), "rb");
    if (file == nullptr) return {};
    std::string contents;
    char chunk[128];
    std::size_t got = 0;
    while ((got = std::fread(chunk, 1, sizeof(chunk), file)) > 0) contents.append(chunk, got);
    std::fclose(file);
    return contents;
}

} // namespace

int main() {
    using namespace vr::psp;

    const std::string root = make_root();
    write_host_file(root + "/data.txt", "hello vr");

    // ---- mount and open -----------------------------------------------------
    {
        Vfs vfs;
        expect(!vfs.mounted(), "vfs starts unmounted");
        expect(vfs.open("/data.txt", 1u) == kErrorPermissionDenied, "open without a root is refused");

        vfs.set_root(root);
        expect(vfs.mounted(), "root mounts");
        expect(vfs.root() == root, "root path kept");

        const std::int32_t handle = vfs.open("/data.txt", static_cast<std::uint32_t>(VfsOpen::Read));
        expect(handle > 0, "open existing file for read");
        expect(vfs.open_handle_count() == 1u, "handle table tracks the open");

        // ---- read -----------------------------------------------------------
        std::uint8_t buffer[32] = {};
        const std::int32_t got = vfs.read(handle, buffer, 8u);
        expect(got == 8, "read returns the byte count");
        expect(std::memcmp(buffer, "hello vr", 8) == 0, "read returns the file bytes");

        std::uint8_t extra[8] = {};
        expect(vfs.read(handle, extra, 8u) == 0, "read at end of file returns 0");

        // ---- size and seek --------------------------------------------------
        expect(vfs.size(handle) == 8, "size reports the file length");
        expect(vfs.seek(handle, 6, 0u) == 6, "seek from start");
        std::uint8_t tail[4] = {};
        expect(vfs.read(handle, tail, 2u) == 2 && std::memcmp(tail, "vr", 2) == 0, "read after seek");
        expect(vfs.seek(handle, -2, 2u) == 6, "seek from end");
        expect(vfs.seek(handle, 0, 9u) == kErrorInvalidArgument, "bad whence refused");

        expect(vfs.close(handle) == 0, "close succeeds");
        expect(vfs.open_handle_count() == 0u, "handle table empties");
        expect(vfs.close(handle) == kErrorInvalidHandle, "double close is refused");
    }

    // ---- write, create, append ---------------------------------------------
    {
        Vfs vfs;
        vfs.set_root(root);
        expect(vfs.open("/missing.txt", static_cast<std::uint32_t>(VfsOpen::Read)) == kErrorNotFound,
               "missing file without create is not found");

        const std::int32_t created =
            vfs.open("/new.bin", static_cast<std::uint32_t>(VfsOpen::Write) |
                                     static_cast<std::uint32_t>(VfsOpen::Create));
        expect(created > 0, "create a new file");
        const std::uint8_t payload[3] = {'a', 'b', 'c'};
        expect(vfs.write(created, payload, 3u) == 3, "write three bytes");
        expect(vfs.close(created) == 0, "close after write");
        expect(read_host_file(root + "/new.bin") == "abc", "bytes reached the host file");

        const std::int32_t appended =
            vfs.open("/new.bin", static_cast<std::uint32_t>(VfsOpen::Write) |
                                     static_cast<std::uint32_t>(VfsOpen::Append));
        const std::uint8_t more[2] = {'d', 'e'};
        expect(vfs.write(appended, more, 2u) == 2, "append two bytes");
        expect(vfs.close(appended) == 0, "close appender");
        expect(read_host_file(root + "/new.bin") == "abcde", "append preserved the file");

        const std::int32_t truncated = vfs.open("/new.bin", static_cast<std::uint32_t>(VfsOpen::Write) |
                                                                  static_cast<std::uint32_t>(VfsOpen::Truncate));
        expect(truncated > 0, "open for truncate");
        expect(vfs.close(truncated) == 0, "close truncated file");
        expect(read_host_file(root + "/new.bin").empty(), "truncate emptied the file");

        const std::int32_t read_only = vfs.open("/data.txt", static_cast<std::uint32_t>(VfsOpen::Read));
        const std::uint8_t byte = 'x';
        expect(vfs.write(read_only, &byte, 1u) == kErrorPermissionDenied, "write on a read handle is refused");
        expect(vfs.close(read_only) == 0, "close read handle");
    }

    // ---- path containment --------------------------------------------------
    {
        Vfs vfs;
        vfs.set_root(root);
        expect(vfs.open("/../etc/passwd", static_cast<std::uint32_t>(VfsOpen::Read)) == kErrorPermissionDenied,
               "parent traversal is refused");
        expect(vfs.open("/sub/../../etc/passwd", static_cast<std::uint32_t>(VfsOpen::Read)) == kErrorPermissionDenied,
               "nested traversal is refused");
        expect(vfs.open("/", static_cast<std::uint32_t>(VfsOpen::Read)) == kErrorPermissionDenied,
               "the root itself is not a file");
        expect(vfs.open("data.txt", static_cast<std::uint32_t>(VfsOpen::Read)) > 0,
               "a path without a leading slash resolves");
        expect(vfs.open("", static_cast<std::uint32_t>(VfsOpen::Read)) == kErrorPermissionDenied,
               "empty path is refused");
        expect(vfs.open("/data.txt", 0u) == kErrorInvalidArgument, "zero flags are refused");
    }

    // ---- unmount closes handles -------------------------------------------
    {
        Vfs vfs;
        vfs.set_root(root);
        const std::int32_t handle = vfs.open("/data.txt", static_cast<std::uint32_t>(VfsOpen::Read));
        expect(handle > 0, "open before unmount");
        vfs.unmount();
        expect(!vfs.mounted(), "unmount clears the root");
        expect(vfs.open_handle_count() == 0u, "unmount closes every handle");
        expect(vfs.read(handle, nullptr, 0u) == kErrorInvalidHandle, "stale handle is refused");
    }

    std::remove((root + "/data.txt").c_str());
    std::remove((root + "/new.bin").c_str());
    std::remove(root.c_str());

    if (failures == 0) {
        std::cout << "psp_vfs_tests: all checks passed\n";
        return 0;
    }
    std::cerr << "psp_vfs_tests: " << failures << " failure(s)\n";
    return 1;
}
