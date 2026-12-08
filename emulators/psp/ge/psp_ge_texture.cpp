#include "psp_ge_texture.h"

#include <cmath>

#include "../memory/psp_memory.h"

namespace vr::psp {
namespace {

[[nodiscard]] std::uint8_t format_bits_per_texel(GeTextureFormat format) noexcept {
    switch (format) {
    case GeTextureFormat::Rgb565:
    case GeTextureFormat::Rgba5551:
    case GeTextureFormat::Rgba4444:
        return 16;
    case GeTextureFormat::Rgba8888:
        return 32;
    case GeTextureFormat::Clut4:
        return 4;
    case GeTextureFormat::Clut8:
        return 8;
    default:
        return 0;
    }
}

} // namespace

GeTextureSampler::GeTextureSampler(const PspMemory& memory, const GeState& state)
    : memory_(memory), state_(state) {}

bool GeTextureSampler::usable() const noexcept {
    if (state_.texture_width <= 0 || state_.texture_height <= 0) return false;
    if (state_.texture_swizzle) return false;
    return format_bits_per_texel(state_.texture_format) != 0;
}

std::uint32_t GeTextureSampler::resolve(std::uint32_t address) const noexcept {
    if (memory_.contains(address)) return address;
    return PspMemory::kVramBase + (address & (PspMemory::kVramSize - 1u));
}

int GeTextureSampler::wrap(int value, int limit, std::uint32_t mode) const noexcept {
    if (limit <= 0) return 0;
    if (mode == 1u) {
        if (value < 0) return 0;
        if (value >= limit) return limit - 1;
        return value;
    }
    const int wrapped = value % limit;
    return wrapped < 0 ? wrapped + limit : wrapped;
}

std::uint32_t GeTextureSampler::palette_entry(std::uint32_t index) const noexcept {
    const GePixelFormat format = static_cast<GePixelFormat>(state_.clut_format & 0x3u);
    const std::uint32_t entry_size = format == GePixelFormat::Rgba8888 ? 4u : 2u;
    const std::uint32_t address = resolve(state_.clut_address + index * entry_size);
    std::uint32_t raw = 0;
    if (entry_size == 4u) {
        (void)memory_.read_u32(address, raw);
    } else {
        std::uint16_t half = 0;
        (void)memory_.read_u16(address, half);
        raw = half;
    }
    return ge_decode_color(raw, format);
}

std::uint32_t GeTextureSampler::texel(int x, int y) const noexcept {
    const int stride = state_.texture_stride > 0 ? static_cast<int>(state_.texture_stride)
                                                 : state_.texture_width;
    const std::uint32_t base = resolve(state_.texture_address);
    const auto row = static_cast<std::uint32_t>(y) * static_cast<std::uint32_t>(stride);

    switch (state_.texture_format) {
    case GeTextureFormat::Rgba8888: {
        std::uint32_t raw = 0;
        (void)memory_.read_u32(base + (row + static_cast<std::uint32_t>(x)) * 4u, raw);
        return raw;
    }
    case GeTextureFormat::Rgb565:
    case GeTextureFormat::Rgba5551:
    case GeTextureFormat::Rgba4444: {
        std::uint16_t raw = 0;
        (void)memory_.read_u16(base + (row + static_cast<std::uint32_t>(x)) * 2u, raw);
        return ge_decode_color(raw, state_.texture_format == GeTextureFormat::Rgb565
                                        ? GePixelFormat::Rgb565
                                        : (state_.texture_format == GeTextureFormat::Rgba5551
                                               ? GePixelFormat::Rgba5551
                                               : GePixelFormat::Rgba4444));
    }
    case GeTextureFormat::Clut8: {
        std::uint8_t index = 0;
        (void)memory_.read_u8(base + row + static_cast<std::uint32_t>(x), index);
        return palette_entry(index);
    }
    case GeTextureFormat::Clut4: {
        const std::uint32_t byte_offset = base + row + (static_cast<std::uint32_t>(x) / 2u);
        std::uint8_t packed = 0;
        (void)memory_.read_u8(byte_offset, packed);
        const std::uint32_t index =
            (x & 1) == 0 ? (packed & 0xFu) : ((packed >> 4) & 0xFu);
        return palette_entry(index);
    }
    default:
        return 0x00000000u;
    }
}

std::uint32_t GeTextureSampler::sample(float u, float v) const noexcept {
    if (!usable()) return 0xFFFFFFFFu;

    const auto width = static_cast<float>(state_.texture_width);
    const auto height = static_cast<float>(state_.texture_height);

    float su = u * state_.texture_scale_u + state_.texture_offset_u;
    float sv = v * state_.texture_scale_v + state_.texture_offset_v;

    auto x = static_cast<int>(std::floor(su * width));
    auto y = static_cast<int>(std::floor(sv * height));

    x = wrap(x, state_.texture_width, state_.texture_wrap & 0x3u);
    y = wrap(y, state_.texture_height, (state_.texture_wrap >> 8) & 0x3u);
    return texel(x, y);
}

} // namespace vr::psp
