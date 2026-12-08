#pragma once

#include <cstdint>

#include "psp_ge_registers.h"
#include "psp_ge_target.h"
#include "psp_ge_texture.h"

namespace vr::psp {

class PspMemory;

struct GeRasterVertex {
    float x{0.0f};
    float y{0.0f};
    float z{0.0f}; // 0..1 window depth
    float u{0.0f};
    float v{0.0f};
    std::uint32_t color{0xFFFFFFFFu};
    float inv_w{1.0f};
    bool discard{false}; // vertex projected behind the eye
};

struct GeRasterStats {
    std::uint32_t triangles{0};
    std::uint32_t fragments{0};
    std::uint32_t rejected_scissor{0};
    std::uint32_t rejected_alpha{0};
    std::uint32_t rejected_depth{0};
};

class GeRasterizer {
public:
    GeRasterizer(const GeState& state, const PspMemory& memory, GeRasterTarget& target);

    void draw_point(const GeRasterVertex& vertex);
    void draw_line(const GeRasterVertex& a, const GeRasterVertex& b);
    void draw_triangle(const GeRasterVertex& a, const GeRasterVertex& b, const GeRasterVertex& c);
    void draw_sprite(const GeRasterVertex& top_left, const GeRasterVertex& bottom_right);

    [[nodiscard]] const GeRasterStats& stats() const noexcept { return stats_; }
    void reset_stats() noexcept { stats_ = GeRasterStats{}; }
    [[nodiscard]] bool texture_available() const noexcept { return sampler_.usable(); }

private:
    void shade(int x, int y, float z, float u, float v, std::uint32_t color);
    [[nodiscard]] bool in_scissor(int x, int y) const noexcept;
    [[nodiscard]] bool alpha_passes(std::uint32_t color) const noexcept;
    [[nodiscard]] std::uint32_t texture_color(std::uint32_t color, float u, float v) const noexcept;
    [[nodiscard]] std::uint32_t blend(std::uint32_t source, std::uint32_t destination) const noexcept;

    const GeState& state_;
    GeRasterTarget& target_;
    GeTextureSampler sampler_;
    GeRasterStats stats_{};
};

} // namespace vr::psp
