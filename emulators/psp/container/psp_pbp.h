#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace vr::psp {

enum class PspPbpSection : std::uint8_t {
    ParamSfo = 0,
    Icon0,
    Icon1,
    Pic0,
    Pic1,
    Snd0,
    DataPsp,
    DataPsar,
    Count
};

enum class PspPbpStatus : std::uint8_t {
    Ok,
    InvalidArgument,
    InvalidMagic,
    InvalidHeader,
    InvalidSectionTable
};

struct PspPbpRange {
    std::uint32_t offset{0};
    std::uint32_t size{0};
};

struct PspPbpInfo {
    std::uint32_t version{0};
    std::array<PspPbpRange, static_cast<std::size_t>(PspPbpSection::Count)> sections{};

    [[nodiscard]] std::span<const std::uint8_t> section(
        std::span<const std::uint8_t> image, PspPbpSection id) const noexcept;
};

class PspPbpParser {
public:
    // Parses the container directory only. It does not decrypt, decompress,
    // interpret PARAM.SFO, or claim that DATA.PSP is directly executable.
    [[nodiscard]] PspPbpStatus parse(
        std::span<const std::uint8_t> image, PspPbpInfo& result) const noexcept;
};

} // namespace vr::psp
