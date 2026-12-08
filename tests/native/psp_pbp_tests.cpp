#include "psp_pbp.h"

#include <cstdlib>
#include <iostream>
#include <vector>

using namespace vr::psp;

namespace {
int failures = 0;
void expect(bool condition, const char* message) {
    if (!condition) { std::cerr << "FAIL: " << message << '\\n'; ++failures; }
}
void put32(std::vector<std::uint8_t>& bytes, std::size_t offset, std::uint32_t value) {
    for (std::uint32_t i = 0; i < 4; ++i)
        bytes[offset + i] = static_cast<std::uint8_t>(value >> (i * 8u));
}
std::vector<std::uint8_t> make_pbp() {
    std::vector<std::uint8_t> image(48, 0);
    image[1] = 'P'; image[2] = 'B'; image[3] = 'P';
    put32(image, 4, 0x00010000u);
    for (std::size_t i = 0; i < 8; ++i) put32(image, 8 + i * 4, 40u);
    put32(image, 8 + 6 * 4, 44u);
    put32(image, 8 + 7 * 4, 48u);
    image[40] = 0x53; image[41] = 0x46; image[42] = 0x4Fu; image[43] = 0x00u;
    return image;
}
}

int main() {
    PspPbpParser parser;
    PspPbpInfo info{};
    auto image = make_pbp();
    expect(parser.parse(image, info) == PspPbpStatus::Ok, "parse valid PBP");
    expect(info.version == 0x00010000u, "read PBP version");
    expect(info.section(image, PspPbpSection::ParamSfo).size() == 4, "extract PARAM.SFO range");
    expect(info.section(image, PspPbpSection::DataPsp).empty(), "empty DATA.PSP section is valid");
    expect(info.section(image, PspPbpSection::DataPsar).empty(), "empty DATA.PSAR section is valid");

    auto bad_magic = image;
    bad_magic[1] = 'X';
    expect(parser.parse(bad_magic, info) == PspPbpStatus::InvalidMagic, "reject invalid PBP magic");

    auto descending = image;
    put32(descending, 8 + 5 * 4, 45u);
    put32(descending, 8 + 6 * 4, 44u);
    expect(parser.parse(descending, info) == PspPbpStatus::InvalidSectionTable,
           "reject descending section offsets");

    auto out_of_bounds = image;
    put32(out_of_bounds, 8 + 7 * 4, 100u);
    expect(parser.parse(out_of_bounds, info) == PspPbpStatus::InvalidSectionTable,
           "reject section offset beyond image");

    std::vector<std::uint8_t> truncated(39, 0);
    expect(parser.parse(truncated, info) == PspPbpStatus::InvalidArgument,
           "reject truncated PBP header");

    if (failures != 0) {
        std::cerr << failures << " PBP parser test(s) failed\\n";
        return EXIT_FAILURE;
    }
    std::cout << "All PSP PBP parser tests passed\\n";
    return EXIT_SUCCESS;
}
