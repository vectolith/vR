#include "psp_ge_texture.h"

#include <algorithm>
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

// Swizzled textures are stored as 16-byte-wide, 8-row-tall tiles, laid out
// left to right then top to bottom (the layout PPSSPP reproduces when it
// uploads a swizzled texture).
[[nodiscard]] std::uint32_t swizzled_texel_offset(int x, int y, int stride_texels,
                                                 int bits_per_texel) noexcept {
    const std::uint32_t byte_x =
        (static_cast<std::uint32_t>(x) * static_cast<std::uint32_t>(bits_per_texel)) / 8u;
    const std::uint32_t row_bytes =
        (static_cast<std::uint32_t>(stride_texels) * static_cast<std::uint32_t>(bits_per_texel)) / 8u;
    const std::uint32_t tiles_per_row = std::max<std::uint32_t>(1u, row_bytes / 16u);
    const std::uint32_t tile =
        (static_cast<std::uint32_t>(y) / 8u) * tiles_per_row + (byte_x / 16u);
    return tile * 128u + (static_cast<std::uint32_t>(y) % 8u) * 16u + (byte_x % 16u);
}

} // namespace

GeTextureSampler::GeTextureSampler(const PspMemory& memory, const GeState& state)
    : memory_(memory), state_(state) {}

bool GeTextureSampler::usable() const noexcept {
    if (state_.texture_width <= 0 || state_.texture_height <= 0) return false;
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
    if (mode == 2u) {
        // Mirrored wrap.
        const int period = limit * 2;
        int mirrored = value % period;
        if (mirrored < 0) mirrored += period;
        return mirrored < limit ? mirrored : period - mirrored - 1;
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
    const int bits = format_bits_per_texel(state_.texture_format);
    const std::uint32_t offset =
        state_.texture_swizzle
            ? swizzled_texel_offset(x, y, stride, bits)
            : (static_cast<std::uint32_t>(y) * static_cast<std::uint32_t>(stride) +
               static_cast<std::uint32_t>(x)) * static_cast<std::uint32_t>(bits) / 8u;

    switch (state_.texture_format) {
    case GeTextureFormat::Rgba8888: {
        std::uint32_t raw = 0;
        (void)memory_.read_u32(base + offset, raw);
        return raw;
    }
    case GeTextureFormat::Rgb565:
    case GeTextureFormat::Rgba5551:
    case GeTextureFormat::Rgba4444: {
        std::uint16_t raw = 0;
        (void)memory_.read_u16(base + offset, raw);
        return ge_decode_color(raw, state_.texture_format == GeTextureFormat::Rgb565
                                        ? GePixelFormat::Rgb565
                                        : (state_.texture_format == GeTextureFormat::Rgba5551
                                               ? GePixelFormat::Rgba5551
                                               : GePixelFormat::Rgba4444));
    }
    case GeTextureFormat::Clut8: {
        std::uint8_t index = 0;
        (void)memory_.read_u8(base + offset, index);
        return palette_entry(index);
    }
    case GeTextureFormat::Clut4: {
        const std::uint32_t byte_offset = base + offset;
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

    const float su = u * state_.texture_scale_u + state_.texture_offset_u;
    const float sv = v * state_.texture_scale_v + state_.texture_offset_v;

    const float fx = su * width;
    const float fy = sv * height;

    const std::uint32_t wrap_u = state_.texture_wrap & 0x3u;
    const std::uint32_t wrap_v = (state_.texture_wrap >> 8) & 0x3u;

    // Bit 0 of TexFilter selects bilinear filtering; 0 keeps nearest sampling.
    if ((state_.texture_filter & 1u) == 0u) {
        return texel(wrap(static_cast<int>(std::floor(fx)), state_.texture_width, wrap_u),
                     wrap(static_cast<int>(std::floor(fy)), state_.texture_height, wrap_v));
    }

    // Bilinear: sample the four texels around the fragment centre.
    const float px = fx - 0.5f;
    const float py = fy - 0.5f;
    const auto x0 = static_cast<int>(std::floor(px));
    const auto y0 = static_cast<int>(std::floor(py));
    const float tx = px - static_cast<float>(x0);
    const float ty = py - static_cast<float>(y0);

    const std::uint32_t c00 = texel(wrap(x0, state_.texture_width, wrap_u),
                                    wrap(y0, state_.texture_height, wrap_v));
    const std::uint32_t c10 = texel(wrap(x0 + 1, state_.texture_width, wrap_u),
                                    wrap(y0, state_.texture_height, wrap_v));
    const std::uint32_t c01 = texel(wrap(x0, state_.texture_width, wrap_u),
                                    wrap(y0 + 1, state_.texture_height, wrap_v));
    const std::uint32_t c11 = texel(wrap(x0 + 1, state_.texture_width, wrap_u),
                                    wrap(y0 + 1, state_.texture_height, wrap_v));

    const auto channel = [](std::uint32_t color, int shift) {
        return static_cast<float>((color >> shift) & 0xFFu);
    };
    const auto bilinear = [&](int shift) {
        const float top = channel(c00, shift) * (1.0f - tx) + channel(c10, shift) * tx;
        const float bottom = channel(c01, shift) * (1.0f - tx) + channel(c11, shift) * tx;
        const float value = top * (1.0f - ty) + bottom * ty;
        return static_cast<std::uint32_t>(std::clamp(value + 0.5f, 0.0f, 255.0f));
    };

    return (bilinear(24) << 24) | (bilinear(16) << 16) | (bilinear(8) << 8) | bilinear(0);
}

} // namespace vr::psp
