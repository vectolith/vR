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


// DXT blocks are byte-packed and often unaligned, so every field is assembled
// from individual bytes.
[[nodiscard]] std::uint32_t read_le(const PspMemory& memory, std::uint32_t address,
                                    int bytes) noexcept {
    std::uint32_t value = 0;
    for (int i = 0; i < bytes; ++i) {
        std::uint8_t byte = 0;
        if (!memory.read_u8(address + static_cast<std::uint32_t>(i), byte)) return 0;
        value |= static_cast<std::uint32_t>(byte) << (8 * i);
    }
    return value;
}

[[nodiscard]] bool format_is_dxt(GeTextureFormat format) noexcept {
    return format == GeTextureFormat::Dxt1 || format == GeTextureFormat::Dxt3 ||
           format == GeTextureFormat::Dxt5;
}

[[nodiscard]] std::uint32_t expand_565(std::uint16_t raw, int& r, int& g, int& b) noexcept {
    r = static_cast<int>(((raw >> 11) & 0x1Fu) * 255 / 31);
    g = static_cast<int>(((raw >> 5) & 0x3Fu) * 255 / 63);
    b = static_cast<int>((raw & 0x1Fu) * 255 / 31);
    return 0xFF000000u | (static_cast<std::uint32_t>(r) << 16) |
           (static_cast<std::uint32_t>(g) << 8) | static_cast<std::uint32_t>(b);
}

// Decodes one texel of a DXT colour block. dxt1 allows the three colour plus
// transparent mode; DXT3 and DXT5 always use four interpolated colours.
[[nodiscard]] std::uint32_t dxt_color_texel(const PspMemory& memory, std::uint32_t block,
                                           int x, int y, bool allow_transparent) noexcept {
    const auto c0 = static_cast<std::uint16_t>(read_le(memory, block, 2));
    const auto c1 = static_cast<std::uint16_t>(read_le(memory, block + 2u, 2));
    const std::uint32_t bits = read_le(memory, block + 4u, 4);

    int r0 = 0;
    int g0 = 0;
    int b0 = 0;
    int r1 = 0;
    int g1 = 0;
    int b1 = 0;
    const std::uint32_t packed0 = expand_565(c0, r0, g0, b0);
    const std::uint32_t packed1 = expand_565(c1, r1, g1, b1);

    const std::uint32_t index = (bits >> (2u * static_cast<std::uint32_t>(y * 4 + x))) & 0x3u;
    const bool four_colour = !allow_transparent || c0 > c1;

    int r = 0;
    int g = 0;
    int b = 0;
    if (index == 0u) {
        return packed0;
    } else if (index == 1u) {
        return packed1;
    } else if (index == 2u) {
        if (four_colour) {
            r = (2 * r0 + r1) / 3; g = (2 * g0 + g1) / 3; b = (2 * b0 + b1) / 3;
        } else {
            r = (r0 + r1) / 2; g = (g0 + g1) / 2; b = (b0 + b1) / 2;
        }
    } else {
        if (!four_colour) return 0x00000000u;
        r = (r0 + 2 * r1) / 3; g = (g0 + 2 * g1) / 3; b = (b0 + 2 * b1) / 3;
    }

    return 0xFF000000u | (static_cast<std::uint32_t>(r) << 16) |
           (static_cast<std::uint32_t>(g) << 8) | static_cast<std::uint32_t>(b);
}

[[nodiscard]] std::uint32_t dxt_alpha_texel(const PspMemory& memory, std::uint32_t block,
                                            GeTextureFormat format, int x, int y) noexcept {
    if (format == GeTextureFormat::Dxt3) {
        const std::uint32_t low = read_le(memory, block, 4);
        const std::uint32_t high = read_le(memory, block + 4u, 4);
        const int index = y * 4 + x;
        const std::uint32_t packed = index < 8 ? low : high;
        const std::uint32_t nibble = (packed >> (4u * static_cast<std::uint32_t>(index % 8))) & 0xFu;
        return nibble * 17u;
    }

    // DXT5: two 8-bit endpoints and sixteen 3-bit indices packed into six bytes.
    const auto a0 = static_cast<std::uint8_t>(read_le(memory, block, 1));
    const auto a1 = static_cast<std::uint8_t>(read_le(memory, block + 1u, 1));

    const std::uint64_t low = read_le(memory, block + 2u, 4);
    const std::uint64_t mid = read_le(memory, block + 6u, 2);
    const std::uint64_t indices = low | (mid << 32);
    const std::uint32_t shift = 3u * static_cast<std::uint32_t>(y * 4 + x);
    const std::uint32_t code = static_cast<std::uint32_t>((indices >> shift) & 0x7u);

    if (code == 0u) return a0;
    if (code == 1u) return a1;
    if (a0 > a1) {
        return static_cast<std::uint32_t>(((8 - code) * a0 + (code - 1) * a1) / 7);
    }
    if (code == 6u) return 0u;
    if (code == 7u) return 255u;
    return static_cast<std::uint32_t>(((6 - code) * a0 + (code - 1) * a1) / 5);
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
    return format_bits_per_texel(state_.texture_format) != 0 || format_is_dxt(state_.texture_format);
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
    case GeTextureFormat::Dxt1:
    case GeTextureFormat::Dxt3:
    case GeTextureFormat::Dxt5: {
        const int blocks_per_row = stride / 4 > 0 ? stride / 4 : 1;
        const std::uint32_t block_bytes = state_.texture_format == GeTextureFormat::Dxt1 ? 8u : 16u;
        const std::uint32_t block = base + (static_cast<std::uint32_t>(y / 4) *
                                                static_cast<std::uint32_t>(blocks_per_row) +
                                            static_cast<std::uint32_t>(x / 4)) * block_bytes;
        const int px = x & 3;
        const int py = y & 3;
        const bool is_dxt1 = state_.texture_format == GeTextureFormat::Dxt1;
        const std::uint32_t colour =
            is_dxt1 ? dxt_color_texel(memory_, block, px, py, true)
                    : dxt_color_texel(memory_, block + 8u, px, py, false);
        if (is_dxt1) return colour;
        const std::uint32_t alpha = dxt_alpha_texel(memory_, block, state_.texture_format, px, py);
        return (alpha << 24) | (colour & 0x00FFFFFFu);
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
