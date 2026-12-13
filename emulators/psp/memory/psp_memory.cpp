#include "psp_memory.h"

#include <algorithm>

namespace vr::psp {

PspMemory::PspMemory()
    : ram_(kRamSize, 0), vram_(kVramSize, 0), scratchpad_(kScratchpadSize, 0), vectors_(kVectorsSize, 0) {}

PspMemory::Mapping PspMemory::map(std::uint32_t address, std::size_t width) const {
    // The vector page is checked before the kseg aliasing below, because its
    // physical alias (0x00000000) is not RAM.
    if (address >= kVectorsBase && address < kVectorsBase + kVectorsSize) {
        const auto offset = static_cast<std::size_t>(address - kVectorsBase);
        if (width <= vectors_.size() - offset) return {Region::Vectors, offset};
        return {};
    }

    std::uint32_t physical = address;
    if ((address >= 0x80000000u && address <= 0x9FFFFFFFu) ||
        (address >= 0xA0000000u && address <= 0xBFFFFFFFu)) {
        physical = address & 0x1FFFFFFFu;
    }

    const auto in_region = [physical, width](std::uint32_t base, std::size_t size) {
        if (physical < base) return false;
        const auto offset = static_cast<std::size_t>(physical - base);
        return offset <= size && width <= size - offset;
    };

    if (in_region(kRamBase, ram_.size())) {
        return {Region::Ram, static_cast<std::size_t>(physical - kRamBase)};
    }
    if (in_region(kVramBase, vram_.size())) {
        return {Region::Vram, static_cast<std::size_t>(physical - kVramBase)};
    }
    if (in_region(kScratchpadBase, scratchpad_.size())) {
        return {Region::Scratchpad, static_cast<std::size_t>(physical - kScratchpadBase)};
    }
    return {};
}

const std::vector<std::uint8_t>* PspMemory::region_data(Region region) const {
    switch (region) {
    case Region::Ram: return &ram_;
    case Region::Vram: return &vram_;
    case Region::Scratchpad: return &scratchpad_;
    case Region::Vectors: return &vectors_;
    default: return nullptr;
    }
}

std::vector<std::uint8_t>* PspMemory::region_data(Region region) {
    switch (region) {
    case Region::Ram: return &ram_;
    case Region::Vram: return &vram_;
    case Region::Scratchpad: return &scratchpad_;
    case Region::Vectors: return &vectors_;
    default: return nullptr;
    }
}

bool PspMemory::contains(std::uint32_t address, std::size_t width) const {
    return width > 0 && map(address, width).region != Region::Invalid;
}

bool PspMemory::read_u8(std::uint32_t address, std::uint8_t& value) const {
    const auto mapping = map(address, 1);
    const auto* region = region_data(mapping.region);
    if (region == nullptr) return false;
    value = (*region)[mapping.offset];
    return true;
}

bool PspMemory::read_u16(std::uint32_t address, std::uint16_t& value) const {
    if ((address & 1u) != 0u) return false;
    const auto mapping = map(address, 2);
    const auto* region = region_data(mapping.region);
    if (region == nullptr) return false;
    value = static_cast<std::uint16_t>((*region)[mapping.offset]) |
            static_cast<std::uint16_t>(static_cast<std::uint16_t>((*region)[mapping.offset + 1u]) << 8u);
    return true;
}

bool PspMemory::read_u32(std::uint32_t address, std::uint32_t& value) const {
    if ((address & 3u) != 0u) return false;
    const auto mapping = map(address, 4);
    const auto* region = region_data(mapping.region);
    if (region == nullptr) return false;
    value = static_cast<std::uint32_t>((*region)[mapping.offset]) |
            (static_cast<std::uint32_t>((*region)[mapping.offset + 1u]) << 8u) |
            (static_cast<std::uint32_t>((*region)[mapping.offset + 2u]) << 16u) |
            (static_cast<std::uint32_t>((*region)[mapping.offset + 3u]) << 24u);
    return true;
}

bool PspMemory::write_u8(std::uint32_t address, std::uint8_t value) {
    const auto mapping = map(address, 1);
    auto* region = region_data(mapping.region);
    if (region == nullptr) return false;
    (*region)[mapping.offset] = value;
    return true;
}

bool PspMemory::write_u16(std::uint32_t address, std::uint16_t value) {
    if ((address & 1u) != 0u) return false;
    const auto mapping = map(address, 2);
    auto* region = region_data(mapping.region);
    if (region == nullptr) return false;
    (*region)[mapping.offset] = static_cast<std::uint8_t>(value & 0xFFu);
    (*region)[mapping.offset + 1u] = static_cast<std::uint8_t>((value >> 8u) & 0xFFu);
    return true;
}

bool PspMemory::write_u32(std::uint32_t address, std::uint32_t value) {
    if ((address & 3u) != 0u) return false;
    const auto mapping = map(address, 4);
    auto* region = region_data(mapping.region);
    if (region == nullptr) return false;
    for (std::uint32_t i = 0; i < 4u; ++i) {
        (*region)[mapping.offset + i] = static_cast<std::uint8_t>((value >> (i * 8u)) & 0xFFu);
    }
    return true;
}

bool PspMemory::write_bytes(std::uint32_t address, const std::uint8_t* data, std::size_t width) {
    if (data == nullptr || width == 0) return false;
    const auto mapping = map(address, width);
    auto* region = region_data(mapping.region);
    if (region == nullptr) return false;
    std::copy_n(data, width, region->begin() + static_cast<std::ptrdiff_t>(mapping.offset));
    return true;
}

bool PspMemory::fill_bytes(std::uint32_t address, std::uint8_t value, std::size_t width) {
    if (width == 0) return false;
    const auto mapping = map(address, width);
    auto* region = region_data(mapping.region);
    if (region == nullptr) return false;
    std::fill_n(region->begin() + static_cast<std::ptrdiff_t>(mapping.offset), width, value);
    return true;
}

} // namespace vr::psp
