#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace vr::psp {

class PspMemory {
public:
    static constexpr std::uint32_t kRamBase = 0x08000000u;
    static constexpr std::size_t kRamSize = 32u * 1024u * 1024u;
    static constexpr std::uint32_t kVramBase = 0x04000000u;
    static constexpr std::size_t kVramSize = 2u * 1024u * 1024u;
    static constexpr std::uint32_t kScratchpadBase = 0x00010000u;
    static constexpr std::size_t kScratchpadSize = 16u * 1024u;

    // The exception vector page. The Allegrex jumps to 0x80000080, which is not
    // backed by main RAM, so the kernel needs a writable page there to install its
    // handler. 64 KiB matches the size the hardware reserves for it.
    static constexpr std::uint32_t kVectorsBase = 0x80000000u;
    static constexpr std::size_t kVectorsSize = 64u * 1024u;

    PspMemory();

    [[nodiscard]] bool contains(std::uint32_t address, std::size_t width = 1) const;
    [[nodiscard]] bool read_u8(std::uint32_t address, std::uint8_t& value) const;
    [[nodiscard]] bool read_u16(std::uint32_t address, std::uint16_t& value) const;
    [[nodiscard]] bool read_u32(std::uint32_t address, std::uint32_t& value) const;
    [[nodiscard]] bool write_u8(std::uint32_t address, std::uint8_t value);
    [[nodiscard]] bool write_u16(std::uint32_t address, std::uint16_t value);
    [[nodiscard]] bool write_u32(std::uint32_t address, std::uint32_t value);
    [[nodiscard]] bool write_bytes(std::uint32_t address, const std::uint8_t* data, std::size_t width);
    [[nodiscard]] bool fill_bytes(std::uint32_t address, std::uint8_t value, std::size_t width);

private:
    enum class Region : std::uint8_t { Invalid, Ram, Vram, Scratchpad, Vectors };
    struct Mapping {
        Region region{Region::Invalid};
        std::size_t offset{0};
    };

    [[nodiscard]] Mapping map(std::uint32_t address, std::size_t width) const;
    [[nodiscard]] const std::vector<std::uint8_t>* region_data(Region region) const;
    [[nodiscard]] std::vector<std::uint8_t>* region_data(Region region);

    std::vector<std::uint8_t> ram_;
    std::vector<std::uint8_t> vram_;
    std::vector<std::uint8_t> scratchpad_;
    std::vector<std::uint8_t> vectors_;
};

} // namespace vr::psp
