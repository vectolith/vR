#include "psp_sfo.h"

#include <cstdlib>
#include <iostream>
#include <vector>

using namespace vr::psp;

namespace {
int failures = 0;
void expect(bool condition, const char* message) {
    if (!condition) { std::cerr << "FAIL: " << message << '\n'; ++failures; }
}
void put16(std::vector<std::uint8_t>& bytes, std::size_t offset, std::uint16_t value) {
    bytes[offset] = static_cast<std::uint8_t>(value);
    bytes[offset + 1] = static_cast<std::uint8_t>(value >> 8u);
}
void put32(std::vector<std::uint8_t>& bytes, std::size_t offset, std::uint32_t value) {
    for (std::uint32_t i = 0; i < 4; ++i)
        bytes[offset + i] = static_cast<std::uint8_t>(value >> (i * 8u));
}
std::vector<std::uint8_t> make_sfo() {
    const char title[] = "Homebrew";
    std::vector<std::uint8_t> bytes(51, 0);
    bytes[1] = 'P'; bytes[2] = 'S'; bytes[3] = 'F';
    put32(bytes, 4, 0x00000101u);
    put32(bytes, 8, 36u);
    put32(bytes, 12, 42u);
    put32(bytes, 16, 1u);
    put16(bytes, 20, 0u);
    put16(bytes, 22, 0x0204u);
    put32(bytes, 24, 9u);
    put32(bytes, 28, 9u);
    put32(bytes, 32, 0u);
    const char key[] = "TITLE";
    for (std::size_t i = 0; i < sizeof(key); ++i) bytes[36 + i] = static_cast<std::uint8_t>(key[i]);
    for (std::size_t i = 0; i < sizeof(title); ++i) bytes[42 + i] = static_cast<std::uint8_t>(title[i]);
    return bytes;
}
}

int main() {
    PspSfoParser parser;
    PspSfoInfo info{};
    auto image = make_sfo();
    expect(parser.parse(image, info) == PspSfoStatus::Ok, "parse valid PARAM.SFO");
    expect(info.entries.size() == 1, "read SFO entry count");
    expect(info.string_value("TITLE") == "Homebrew", "extract title string");
    expect(info.find("MISSING") == nullptr, "missing key returns null");

    auto bad_magic = image;
    bad_magic[1] = 'X';
    expect(parser.parse(bad_magic, info) == PspSfoStatus::InvalidMagic, "reject invalid SFO magic");

    auto bad_key = image;
    put16(bad_key, 20, 0xFFFFu);
    expect(parser.parse(bad_key, info) == PspSfoStatus::InvalidKey, "reject key outside key table");

    auto bad_value = image;
    put32(bad_value, 32, 0xFFFFFFF0u);
    expect(parser.parse(bad_value, info) == PspSfoStatus::InvalidValue, "reject value outside data table");

    auto excessive_count = image;
    put32(excessive_count, 16, 4097u);
    expect(parser.parse(excessive_count, info) == PspSfoStatus::InvalidIndexTable,
           "reject excessive SFO entry count before allocation");

    std::vector<std::uint8_t> truncated(19, 0);
    expect(parser.parse(truncated, info) == PspSfoStatus::InvalidArgument, "reject truncated SFO");

    if (failures != 0) {
        std::cerr << failures << " SFO parser test(s) failed\n";
        return EXIT_FAILURE;
    }
    std::cout << "All PSP SFO parser tests passed\n";
    return EXIT_SUCCESS;
}
