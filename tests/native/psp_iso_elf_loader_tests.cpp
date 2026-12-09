#include "psp_iso_elf_loader.h"
#include "psp_memory.h"

#include <cstdlib>
#include <iostream>
#include <string>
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

void put16(std::vector<std::uint8_t>& bytes, std::size_t offset, std::uint16_t value) {
    bytes[offset] = static_cast<std::uint8_t>(value);
    bytes[offset + 1] = static_cast<std::uint8_t>(value >> 8u);
}

void put32(std::vector<std::uint8_t>& bytes, std::size_t offset, std::uint32_t value) {
    for (std::uint32_t i = 0; i < 4; ++i) {
        bytes[offset + i] = static_cast<std::uint8_t>(value >> (i * 8u));
    }
}

std::vector<std::uint8_t> make_elf() {
    std::vector<std::uint8_t> image(88, 0);
    image[0] = 0x7F; image[1] = 'E'; image[2] = 'L'; image[3] = 'F';
    image[4] = 1; image[5] = 1; image[6] = 1;
    put16(image, 16, 2);
    put16(image, 18, 8);
    put32(image, 20, 1);
    put32(image, 24, PspMemory::kRamBase);
    put32(image, 28, 52);
    put16(image, 40, 52);
    put16(image, 42, 32);
    put16(image, 44, 1);
    put32(image, 52, 1);
    put32(image, 56, 84);
    put32(image, 60, PspMemory::kRamBase);
    put32(image, 68, 4);
    put32(image, 72, 8);
    put32(image, 76, 5);
    put32(image, 80, 4);
    image[84] = 0x21; image[85] = 0x43; image[86] = 0x65; image[87] = 0x87;
    return image;
}

std::vector<std::uint8_t> record(
    std::uint32_t sector, std::uint32_t size, std::uint8_t flags, std::string name) {
    const auto name_length = name.size();
    const auto length = 33u + name_length + ((name_length % 2u) == 0u ? 1u : 0u);
    std::vector<std::uint8_t> item(length, 0);
    item[0] = static_cast<std::uint8_t>(length);
    put32(item, 2, sector);
    put32(item, 10, size);
    item[25] = flags;
    item[28] = 1;
    item[31] = 1;
    item[32] = static_cast<std::uint8_t>(name_length);
    for (std::size_t i = 0; i < name_length; ++i) {
        item[33 + i] = static_cast<std::uint8_t>(name[i]);
    }
    return item;
}

void write_records(std::vector<std::uint8_t>& image, std::size_t sector,
                   const std::vector<std::vector<std::uint8_t>>& records) {
    auto offset = sector * PspIso9660Image::kSectorSize;
    for (const auto& item : records) {
        for (const auto byte : item) image[offset++] = byte;
    }
}

std::vector<std::uint8_t> make_iso(
    const std::vector<std::uint8_t>& executable, std::uint32_t recorded_size = 0) {
    constexpr auto sector_size = PspIso9660Image::kSectorSize;
    if (recorded_size == 0) recorded_size = static_cast<std::uint32_t>(executable.size());
    std::vector<std::uint8_t> image(32u * sector_size, 0);
    const auto pvd = 16u * sector_size;
    image[pvd] = 1; image[pvd + 1] = 'C'; image[pvd + 2] = 'D';
    image[pvd + 3] = '0'; image[pvd + 4] = '0'; image[pvd + 5] = '1';
    image[pvd + 6] = 1;
    put16(image, pvd + 128, sector_size);

    const auto root = record(20, sector_size, 2, std::string(1, '\0'));
    for (std::size_t i = 0; i < root.size(); ++i) image[pvd + 156 + i] = root[i];

    write_records(image, 20, {
        record(20, sector_size, 2, std::string(1, '\0')),
        record(20, sector_size, 2, std::string(1, '\1')),
        record(21, sector_size, 2, "PSP_GAME")
    });
    write_records(image, 21, {
        record(21, sector_size, 2, std::string(1, '\0')),
        record(20, sector_size, 2, std::string(1, '\1')),
        record(22, recorded_size, 0, "EBOOT.ELF;1")
    });
    for (std::size_t i = 0; i < executable.size(); ++i) {
        image[22u * sector_size + i] = executable[i];
    }
    return image;
}
} // namespace

int main() {
    PspIsoElfLoader loader;
    PspMemory memory;
    PspElfLoadResult result{};
    const auto executable = make_elf();
    const auto image = make_iso(executable);
    PspIso9660Image iso;
    expect(iso.open(image) == PspIsoStatus::Ok, "open ISO containing raw ELF");
    expect(loader.load(iso, "PSP_GAME/EBOOT.ELF", memory, result) ==
               PspIsoElfLoadStatus::Ok,
           "load raw ELF executable from ISO");
    expect(result.entry_point == PspMemory::kRamBase && result.loaded_segments == 1,
           "report loaded ELF entry and segment count");

    std::uint32_t word = 0;
    expect(memory.read_u32(PspMemory::kRamBase, word) && word == 0x87654321u,
           "copy ISO ELF segment into guest RAM");
    expect(memory.read_u32(PspMemory::kRamBase + 4u, word) && word == 0,
           "zero-initialize ISO ELF BSS");

    result.entry_point = 1;
    expect(loader.load(iso, "PSP_GAME/MISSING.ELF", memory, result) ==
               PspIsoElfLoadStatus::NotFound && result.entry_point == 0,
           "report missing executable and clear result");
    expect(loader.load(iso, "PSP_GAME", memory, result) ==
               PspIsoElfLoadStatus::IsDirectory,
           "reject directory as executable");

    const auto invalid_image = make_iso(std::vector<std::uint8_t>{1, 2, 3, 4});
    PspIso9660Image invalid_iso;
    expect(invalid_iso.open(invalid_image) == PspIsoStatus::Ok,
           "open ISO containing invalid ELF");
    expect(loader.load(invalid_iso, "PSP_GAME/EBOOT.ELF", memory, result) ==
               PspIsoElfLoadStatus::InvalidElf,
           "reject non-ELF executable from ISO");

    const auto oversized_image = make_iso(
        executable, PspIsoElfLoader::kMaxExecutableBytes + 1u);
    PspIso9660Image oversized_iso;
    expect(oversized_iso.open(oversized_image) == PspIsoStatus::Ok,
           "open ISO with oversized executable record");
    expect(loader.load(oversized_iso, "PSP_GAME/EBOOT.ELF", memory, result) ==
               PspIsoElfLoadStatus::ExecutableTooLarge,
           "reject oversized executable before allocating its contents");

    if (failures != 0) {
        std::cerr << failures << " PSP ISO ELF loader test(s) failed\n";
        return EXIT_FAILURE;
    }
    std::cout << "All PSP ISO ELF loader tests passed\n";
    return EXIT_SUCCESS;
}
