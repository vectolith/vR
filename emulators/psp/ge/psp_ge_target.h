#pragma once

#include <cstdint>

#include "psp_ge_registers.h"

namespace vr::psp {

class PspMemory;

// Destination for rasterised fragments. Colours are 0xAARRGGBB, depth is the
// 16-bit value the GE compares against min/max z.
class GeRasterTarget {
public:
    virtual ~GeRasterTarget() = default;

    [[nodiscard]] virtual int width() const noexcept = 0;
    [[nodiscard]] virtual int height() const noexcept = 0;
    [[nodiscard]] virtual std::uint32_t read_color(int x, int y) const noexcept = 0;
    virtual void write_color(int x, int y, std::uint32_t argb) noexcept = 0;
    [[nodiscard]] virtual bool has_depth() const noexcept = 0;
    [[nodiscard]] virtual std::uint16_t read_depth(int x, int y) const noexcept = 0;
    virtual void write_depth(int x, int y, std::uint16_t depth) noexcept = 0;
};

// Framebuffer and depth buffer living in PSP VRAM, encoded with the pixel format
// currently selected in GeState.
class GeVramTarget final : public GeRasterTarget {
public:
    GeVramTarget(const PspMemory& memory, PspMemory& writable, const GeState& state);

    [[nodiscard]] int width() const noexcept override { return width_; }
    [[nodiscard]] int height() const noexcept override { return height_; }
    [[nodiscard]] std::uint32_t read_color(int x, int y) const noexcept override;
    void write_color(int x, int y, std::uint32_t argb) noexcept override;
    [[nodiscard]] bool has_depth() const noexcept override;
    [[nodiscard]] std::uint16_t read_depth(int x, int y) const noexcept override;
    void write_depth(int x, int y, std::uint16_t depth) noexcept override;

private:
    [[nodiscard]] std::uint32_t color_offset(int x, int y) const noexcept;
    [[nodiscard]] std::uint32_t depth_offset(int x, int y) const noexcept;
    [[nodiscard]] std::uint8_t bytes_per_pixel() const noexcept;

    const PspMemory& read_memory_;
    PspMemory& write_memory_;
    const GeState& state_;
    int width_{512};
    int height_{272};
};

} // namespace vr::psp
