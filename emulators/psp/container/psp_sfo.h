#pragma once

#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace vr::psp {

struct PspSfoEntry {
    std::string_view key;
    std::uint16_t format{0};
    std::span<const std::uint8_t> value;
};

enum class PspSfoStatus : std::uint8_t {
    Ok,
    InvalidArgument,
    InvalidMagic,
    InvalidHeader,
    InvalidIndexTable,
    InvalidKey,
    InvalidValue
};

struct PspSfoInfo {
    std::uint32_t version{0};
    std::vector<PspSfoEntry> entries;

    [[nodiscard]] const PspSfoEntry* find(std::string_view key) const noexcept;
    [[nodiscard]] std::string_view string_value(std::string_view key) const noexcept;
};

class PspSfoParser {
public:
    // Views reference the caller-owned image and remain valid only while it does.
    [[nodiscard]] PspSfoStatus parse(
        std::span<const std::uint8_t> image, PspSfoInfo& result) const;
};

} // namespace vr::psp
