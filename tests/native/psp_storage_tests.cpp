#include "psp_block_source.h"
#include "psp_file_block_source.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <span>
#include <string>
#include <vector>

using namespace vr::psp;

namespace {
int failures = 0;
void expect(bool condition, const char* message) {
    if (!condition) { std::cerr << "FAIL: " << message << '\n'; ++failures; }
}
}

int main() {
    std::vector<std::uint8_t> bytes(64);
    for (std::size_t i = 0; i < bytes.size(); ++i) bytes[i] = static_cast<std::uint8_t>(i);

    PspMemoryBlockSource memory(bytes);
    expect(memory.size() == 64, "memory source reports its size");

    std::uint8_t window[8]{};
    expect(memory.read(10, std::span<std::uint8_t>(window)) == PspStorageStatus::Ok &&
               window[0] == 10 && window[7] == 17,
           "memory source reads at an offset");
    expect(memory.read(0, std::span<std::uint8_t>(window, 0)) == PspStorageStatus::Ok,
           "empty reads succeed");
    expect(memory.read(60, std::span<std::uint8_t>(window)) == PspStorageStatus::OutOfRange,
           "reject reads past the end");
    expect(memory.read(64, std::span<std::uint8_t>(window)) == PspStorageStatus::OutOfRange,
           "reject reads starting at the end");

    PspFileBlockSource file;
    expect(file.open("/tmp/vr_missing_block_source.bin") == PspStorageStatus::InvalidArgument,
           "reject a missing file");
    expect(!file.is_open(), "closed after a failed open");

    const std::string path = "/tmp/vr_block_source_test.bin";
    {
        std::ofstream out(path, std::ios::binary);
        out.write(reinterpret_cast<const char*>(bytes.data()),
                  static_cast<std::streamsize>(bytes.size()));
    }

    expect(file.open(path) == PspStorageStatus::Ok, "open a file-backed source");
    expect(file.is_open() && file.size() == 64, "file source reports its size");

    std::uint8_t head[4]{};
    expect(file.read(4, std::span<std::uint8_t>(head)) == PspStorageStatus::Ok &&
               head[0] == 4 && head[3] == 7,
           "file source reads at an offset");
    expect(file.read(0, std::span<std::uint8_t>(head)) == PspStorageStatus::Ok && head[0] == 0,
           "file source seeks back");

    std::uint8_t tail[8]{};
    expect(file.read(56, std::span<std::uint8_t>(tail)) == PspStorageStatus::Ok &&
               tail[7] == 63,
           "file source reads a trailing window");
    expect(file.read(60, std::span<std::uint8_t>(tail)) == PspStorageStatus::OutOfRange,
           "file source rejects reads past the end");

    file.close();
    expect(!file.is_open() && file.size() == 0, "file source reports closed state");
    expect(file.read(0, std::span<std::uint8_t>(head)) == PspStorageStatus::InvalidArgument,
           "closed file source refuses reads");
    std::remove(path.c_str());

    if (failures) { std::cerr << failures << " storage tests failed\n"; return EXIT_FAILURE; }
    std::cout << "All PSP storage tests passed\n";
    return EXIT_SUCCESS;
}
