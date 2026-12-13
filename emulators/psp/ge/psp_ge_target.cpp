#include "psp_ge_target.h"

#include "../memory/psp_memory.h"

namespace vr::psp {
namespace {

[[nodiscard]] std::uint32_t resolve_vram(std::uint32_t address) noexcept {
    if (address >= PspMemory::kVramBase && address < PspMemory::kVramBase + PspMemory::kVramSize) {
        return address;
    }
    return PspMemory::kVramBase + (address & (PspMemory::kVramSize - 1u));
}

[[nodiscard]] std::uint32_t decode_pixel(std::uint32_t raw, GePixelFormat format) noexcept {
    return ge_decode_color(raw, format);
}

} // namespace

GeVramTarget::GeVramTarget(const PspMemory& memory, PspMemory& writable, const GeState& state)
    : read_memory_(memory), write_memory_(writable), state_(state) {
    width_ = 512;
    height_ = 272;
}

std::uint8_t GeVramTarget::bytes_per_pixel() const noexcept {
    return state_.frame_format == GePixelFormat::Rgba8888 ? 4u : 2u;
}

std::uint32_t GeVramTarget::color_offset(int x, int y) const noexcept {
    const auto stride = static_cast<std::uint32_t>(state_.frame_stride);
    const auto bpp = bytes_per_pixel();
    return resolve_vram(state_.frame_address + (static_cast<std::uint32_t>(y) * stride +
                                                static_cast<std::uint32_t>(x)) * bpp);
}

std::uint32_t GeVramTarget::depth_offset(int x, int y) const noexcept {
    const auto stride = static_cast<std::uint32_t>(state_.depth_stride);
    return resolve_vram(state_.depth_address + (static_cast<std::uint32_t>(y) * stride +
                                                 static_cast<std::uint32_t>(x)) * 2u);
}

std::uint32_t GeVramTarget::read_color(int x, int y) const noexcept {
    const std::uint32_t address = color_offset(x, y);
    std::uint32_t raw = 0;
    if (bytes_per_pixel() == 4u) {
        (void)read_memory_.read_u32(address, raw);
    } else {
        std::uint16_t half = 0;
        (void)read_memory_.read_u16(address, half);
        raw = half;
    }
    return decode_pixel(raw, state_.frame_format);
}

namespace {

// The GE dithers 8-bit channel values down to the 5/6/4-bit framebuffer formats
// with a fixed 4x4 ordered matrix. Entries are in quarter-LSB units, so a
// channel is nudged by at most half a quantisation step.
constexpr int kDitherMatrix[4][4] = {
    {-4, 0, -3, 1},
    {2, -2, 3, -1},
    {-3, 1, -4, 0},
    {3, -1, 2, -2},
};

[[nodiscard]] std::uint32_t apply_dither(std::uint32_t argb, int x, int y,
                                         GePixelFormat format) noexcept {
    const int offset = kDitherMatrix[y & 3][x & 3];
    // Quantisation step per channel in 8-bit units.
    int step_r = 8, step_g = 8, step_b = 8, step_a = 8;
    switch (format) {
    case GePixelFormat::Rgb565: step_g = 4; break;
    case GePixelFormat::Rgba5551: break;
    case GePixelFormat::Rgba4444:
        step_r = step_g = step_b = step_a = 17;
        break;
    default:
        return argb; // 8888 framebuffers need no dithering
    }

    const auto nudge = [&](int shift, int step) {
        const int value = static_cast<int>((argb >> shift) & 0xFFu) + offset * step / 4;
        return static_cast<std::uint32_t>(value < 0 ? 0 : (value > 255 ? 255 : value));
    };

    return (nudge(24, step_a) << 24) | (nudge(16, step_r) << 16) | (nudge(8, step_g) << 8) |
           nudge(0, step_b);
}

} // namespace

void GeVramTarget::write_color(int x, int y, std::uint32_t argb) noexcept {
    const std::uint32_t address = color_offset(x, y);
    const std::uint32_t shaded = state_.dither_enabled ? apply_dither(argb, x, y, state_.frame_format) : argb;
    const std::uint32_t raw = ge_encode_color(shaded, state_.frame_format);
    if (bytes_per_pixel() == 4u) {
        (void)write_memory_.write_u32(address, raw);
    } else {
        (void)write_memory_.write_u16(address, static_cast<std::uint16_t>(raw & 0xFFFFu));
    }
}

bool GeVramTarget::has_depth() const noexcept {
    return state_.depth_address != 0;
}

std::uint16_t GeVramTarget::read_depth(int x, int y) const noexcept {
    std::uint16_t value = 0;
    (void)read_memory_.read_u16(depth_offset(x, y), value);
    return value;
}

void GeVramTarget::write_depth(int x, int y, std::uint16_t depth) noexcept {
    (void)write_memory_.write_u16(depth_offset(x, y), depth);
}

} // namespace vr::psp
