#include "psp_ge_raster.h"

#include <algorithm>
#include <cmath>

namespace vr::psp {
namespace {

[[nodiscard]] float edge(float ax, float ay, float bx, float by, float px, float py) noexcept {
    return (px - ax) * (by - ay) - (py - ay) * (bx - ax);
}

[[nodiscard]] float channel(std::uint32_t color, int shift) noexcept {
    return static_cast<float>((color >> shift) & 0xFFu) / 255.0f;
}

[[nodiscard]] std::uint32_t pack(float r, float g, float b, float a) noexcept {
    const auto clamp8 = [](float value) {
        const float scaled = std::clamp(value, 0.0f, 1.0f) * 255.0f + 0.5f;
        return static_cast<std::uint32_t>(scaled);
    };
    return (clamp8(a) << 24) | (clamp8(r) << 16) | (clamp8(g) << 8) | clamp8(b);
}

[[nodiscard]] bool compare(GeCompareFunction function, int lhs, int rhs) noexcept {
    switch (function) {
    case GeCompareFunction::Never: return false;
    case GeCompareFunction::Always: return true;
    case GeCompareFunction::Equal: return lhs == rhs;
    case GeCompareFunction::NotEqual: return lhs != rhs;
    case GeCompareFunction::Less: return lhs < rhs;
    case GeCompareFunction::LessOrEqual: return lhs <= rhs;
    case GeCompareFunction::Greater: return lhs > rhs;
    case GeCompareFunction::GreaterOrEqual: return lhs >= rhs;
    default: return true;
    }
}

} // namespace

GeRasterizer::GeRasterizer(const GeState& state, const PspMemory& memory, GeRasterTarget& target)
    : state_(state), target_(target), sampler_(memory, state) {}

bool GeRasterizer::in_scissor(int x, int y) const noexcept {
    if (x < 0 || y < 0) return false;
    if (x >= target_.width() || y >= target_.height()) return false;
    return x >= state_.scissor_left && x <= state_.scissor_right && y >= state_.scissor_top &&
           y <= state_.scissor_bottom;
}

bool GeRasterizer::alpha_passes(std::uint32_t color) const noexcept {
    if (!state_.alpha_test_enabled) return true;
    const int reference = static_cast<int>(state_.alpha_test & 0xFFu);
    const int alpha = static_cast<int>((color >> 24) & 0xFFu);
    return compare(state_.alpha_test_function(), alpha, reference);
}

std::uint32_t GeRasterizer::texture_color(std::uint32_t color, float u, float v) const noexcept {
    const std::uint32_t texel = sampler_.sample(u, v);
    const float tr = channel(texel, 16);
    const float tg = channel(texel, 8);
    const float tb = channel(texel, 0);
    const float ta = channel(texel, 24);
    const float sr = channel(color, 16);
    const float sg = channel(color, 8);
    const float sb = channel(color, 0);
    const float sa = channel(color, 24);

    switch (state_.texture_function()) {
    case GeTextureFunction::Modulate:
        return pack(tr * sr, tg * sg, tb * sb, ta * sa);
    case GeTextureFunction::Decal:
        return pack(tr, tg, tb, ta * sa);
    case GeTextureFunction::Blend: {
        const float er = channel(state_.texture_env_color, 16);
        const float eg = channel(state_.texture_env_color, 8);
        const float eb = channel(state_.texture_env_color, 0);
        return pack(tr * sr + er * (1.0f - sr), tg * sg + eg * (1.0f - sg),
                    tb * sb + eb * (1.0f - sb), ta * sa);
    }
    case GeTextureFunction::Replace:
    default:
        return texel;
    }
}

std::uint32_t GeRasterizer::blend(std::uint32_t source, std::uint32_t destination) const noexcept {
    const float sr = channel(source, 16), sg = channel(source, 8), sb = channel(source, 0),
                sa = channel(source, 24);
    const float dr = channel(destination, 16), dg = channel(destination, 8),
                db = channel(destination, 0), da = channel(destination, 24);

    const auto factor = [](GeBlendFactor f, float s, float d, float fixed) {
        switch (f) {
        case GeBlendFactor::OneMinusSource: return 1.0f - s;
        case GeBlendFactor::Source: return s;
        case GeBlendFactor::Destination: return d;
        case GeBlendFactor::OneMinusDestination: return 1.0f - d;
        case GeBlendFactor::Fixed: return fixed;
        case GeBlendFactor::OneMinusFixed: return 1.0f - fixed;
        default: return 1.0f;
        }
    };

    const float fixed_a_r = channel(state_.blend_fixed_a, 16);
    const float fixed_a_g = channel(state_.blend_fixed_a, 8);
    const float fixed_a_b = channel(state_.blend_fixed_a, 0);
    const float fixed_b_r = channel(state_.blend_fixed_b, 16);
    const float fixed_b_g = channel(state_.blend_fixed_b, 8);
    const float fixed_b_b = channel(state_.blend_fixed_b, 0);

    const auto combine = [this](float s, float d) {
        switch (state_.blend_operation()) {
        case GeBlendOp::Add: return s + d;
        case GeBlendOp::SubtractSourceMinusDestination: return s - d;
        case GeBlendOp::SubtractDestinationMinusSource: return d - s;
        case GeBlendOp::Minimum: return std::min(s, d);
        case GeBlendOp::Maximum: return std::max(s, d);
        case GeBlendOp::AbsoluteDifference: return std::fabs(s - d);
        default: return s;
        }
    };

    // Source and destination factors select alpha weights (the GE blend unit
    // runs off the source and destination alpha); "fixed" factors select the
    // per-channel fixed colours.
    const auto source_weight = [&](float fixed) {
        return factor(state_.blend_source_factor(), sa, da, fixed);
    };
    const auto destination_weight = [&](float fixed) {
        return factor(state_.blend_destination_factor(), sa, da, fixed);
    };

    const float out_r = combine(sr * source_weight(fixed_a_r), dr * destination_weight(fixed_b_r));
    const float out_g = combine(sg * source_weight(fixed_a_g), dg * destination_weight(fixed_b_g));
    const float out_b = combine(sb * source_weight(fixed_a_b), db * destination_weight(fixed_b_b));
    const float out_a = combine(sa * source_weight(1.0f), da * destination_weight(1.0f));
    return pack(out_r, out_g, out_b, out_a);
}

void GeRasterizer::shade(int x, int y, float z, float u, float v, std::uint32_t color) {
    ++stats_.fragments;
    if (!in_scissor(x, y)) {
        ++stats_.rejected_scissor;
        return;
    }

    std::uint32_t result = color;
    if (state_.texture_enabled) {
        if (sampler_.usable()) {
            result = texture_color(color, u, v);
        } else {
            ++stats_.rejected_alpha;
            return;
        }
    }

    if (!alpha_passes(result)) {
        ++stats_.rejected_alpha;
        return;
    }

    auto depth = static_cast<std::uint16_t>(std::clamp(z * 65535.0f, 0.0f, 65535.0f) + 0.5f);
    if (depth < state_.min_z) depth = state_.min_z;
    if (depth > state_.max_z) depth = state_.max_z;

    if (state_.z_test_enabled && target_.has_depth()) {
        const int incoming = static_cast<int>(depth);
        const int stored = static_cast<int>(target_.read_depth(x, y));
        if (!compare(state_.z_test_function(), incoming, stored)) {
            ++stats_.rejected_depth;
            return;
        }
    }

        if (state_.fog_enabled) {
            result = state_.apply_fog(result, depth);
        }

        if (state_.alpha_blend_enabled) {
            result = blend(result, target_.read_color(x, y));
        }

    target_.write_color(x, y, result);

    if (target_.has_depth() && !state_.z_write_disabled) {
        target_.write_depth(x, y, depth);
    }
}

void GeRasterizer::draw_point(const GeRasterVertex& vertex) {
    if (vertex.discard) return;
    shade(static_cast<int>(std::floor(vertex.x)), static_cast<int>(std::floor(vertex.y)), vertex.z,
          vertex.u, vertex.v, vertex.color);
}

void GeRasterizer::draw_line(const GeRasterVertex& a, const GeRasterVertex& b) {
    if (a.discard || b.discard) return;
    const float dx = b.x - a.x;
    const float dy = b.y - a.y;
    const float steps = std::max(std::fabs(dx), std::fabs(dy));
    const int count = static_cast<int>(std::ceil(steps));
    if (count <= 0) {
        draw_point(a);
        return;
    }
    for (int i = 0; i <= count; ++i) {
        const float t = static_cast<float>(i) / static_cast<float>(count);
        const auto x = static_cast<int>(std::floor(a.x + dx * t));
        const auto y = static_cast<int>(std::floor(a.y + dy * t));
        const float z = a.z + (b.z - a.z) * t;
        const float u = a.u + (b.u - a.u) * t;
        const float v = a.v + (b.v - a.v) * t;
        const std::uint32_t color = i == 0 ? a.color : b.color;
        shade(x, y, z, u, v, color);
    }
}

void GeRasterizer::draw_triangle(const GeRasterVertex& a, const GeRasterVertex& b,
                                 const GeRasterVertex& c) {
    if (a.discard || b.discard || c.discard) return;
    ++stats_.triangles;

    float area = edge(a.x, a.y, b.x, b.y, c.x, c.y);
    if (!(std::fabs(area) > 1e-6f)) return;

    if (state_.cull_face_enabled) {
        const bool clockwise = area < 0.0f;
        // 0 culls clockwise faces, 1 culls counter-clockwise faces, anything
        // else disables culling.
        if (state_.cull_mode == 0u && clockwise) return;
        if (state_.cull_mode == 1u && !clockwise) return;
    }

    const int min_x = static_cast<int>(std::floor(std::min({a.x, b.x, c.x})));
    const int max_x = static_cast<int>(std::ceil(std::max({a.x, b.x, c.x})));
    const int min_y = static_cast<int>(std::floor(std::min({a.y, b.y, c.y})));
    const int max_y = static_cast<int>(std::ceil(std::max({a.y, b.y, c.y})));

    const int start_x = std::max({min_x, 0, state_.scissor_left});
    const int end_x = std::min({max_x, target_.width() - 1, state_.scissor_right});
    const int start_y = std::max({min_y, 0, state_.scissor_top});
    const int end_y = std::min({max_y, target_.height() - 1, state_.scissor_bottom});
    if (start_x > end_x || start_y > end_y) return;

    const bool flat = state_.shade_mode == 0u;

    for (int y = start_y; y <= end_y; ++y) {
        for (int x = start_x; x <= end_x; ++x) {
            const float px = static_cast<float>(x) + 0.5f;
            const float py = static_cast<float>(y) + 0.5f;

            const float w0 = edge(b.x, b.y, c.x, c.y, px, py);
            const float w1 = edge(c.x, c.y, a.x, a.y, px, py);
            const float w2 = edge(a.x, a.y, b.x, b.y, px, py);

            if (area > 0.0f) {
                if (w0 < 0.0f || w1 < 0.0f || w2 < 0.0f) continue;
            } else {
                if (w0 > 0.0f || w1 > 0.0f || w2 > 0.0f) continue;
            }

            const float l0 = w0 / area;
            const float l1 = w1 / area;
            const float l2 = w2 / area;

            const float z = l0 * a.z + l1 * b.z + l2 * c.z;

            float u = 0.0f;
            float v = 0.0f;
            if (state_.texture_enabled) {
                const float wsum = l0 * a.inv_w + l1 * b.inv_w + l2 * c.inv_w;
                if (wsum > 1e-6f) {
                    u = (l0 * a.u * a.inv_w + l1 * b.u * b.inv_w + l2 * c.u * c.inv_w) / wsum;
                    v = (l0 * a.v * a.inv_w + l1 * b.v * b.inv_w + l2 * c.v * c.inv_w) / wsum;
                } else {
                    u = l0 * a.u + l1 * b.u + l2 * c.u;
                    v = l0 * a.v + l1 * b.v + l2 * c.v;
                }
            }

            std::uint32_t color = a.color;
            if (!flat) {
                const float r = l0 * channel(a.color, 16) + l1 * channel(b.color, 16) +
                                l2 * channel(c.color, 16);
                const float g = l0 * channel(a.color, 8) + l1 * channel(b.color, 8) +
                                l2 * channel(c.color, 8);
                const float bl = l0 * channel(a.color, 0) + l1 * channel(b.color, 0) +
                                 l2 * channel(c.color, 0);
                const float al = l0 * channel(a.color, 24) + l1 * channel(b.color, 24) +
                                 l2 * channel(c.color, 24);
                color = pack(r, g, bl, al);
            }

            shade(x, y, z, u, v, color);
        }
    }
}

void GeRasterizer::draw_sprite(const GeRasterVertex& top_left, const GeRasterVertex& bottom_right) {
    if (top_left.discard || bottom_right.discard) return;
    const auto corner = [](float x, float y, float u, float v, const GeRasterVertex& source) {
        GeRasterVertex out = source;
        out.x = x;
        out.y = y;
        out.u = u;
        out.v = v;
        return out;
    };

    const float x0 = std::min(top_left.x, bottom_right.x);
    const float x1 = std::max(top_left.x, bottom_right.x);
    const float y0 = std::min(top_left.y, bottom_right.y);
    const float y1 = std::max(top_left.y, bottom_right.y);

    const GeRasterVertex a = corner(x0, y0, top_left.u, top_left.v, top_left);
    const GeRasterVertex b = corner(x1, y0, bottom_right.u, top_left.v, top_left);
    const GeRasterVertex c = corner(x1, y1, bottom_right.u, bottom_right.v, bottom_right);
    const GeRasterVertex d = corner(x0, y1, top_left.u, bottom_right.v, bottom_right);

    draw_triangle(a, b, c);
    draw_triangle(a, c, d);
}

} // namespace vr::psp
