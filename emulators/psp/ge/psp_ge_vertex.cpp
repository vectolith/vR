#include "psp_ge_vertex.h"

#include <cstring>

namespace vr::psp {
namespace {

[[nodiscard]] float fixed12_4(std::int16_t value) noexcept {
    return static_cast<float>(value) / 16.0f;
}

[[nodiscard]] float read_float(const std::uint8_t* data) noexcept {
    float value = 0.0f;
    std::memcpy(&value, data, sizeof(value));
    return value;
}

[[nodiscard]] std::uint16_t read_u16(const std::uint8_t* data) noexcept {
    return static_cast<std::uint16_t>(data[0] | (static_cast<std::uint16_t>(data[1]) << 8));
}

[[nodiscard]] std::uint32_t read_u32(const std::uint8_t* data) noexcept {
    return static_cast<std::uint32_t>(data[0]) |
           (static_cast<std::uint32_t>(data[1]) << 8) |
           (static_cast<std::uint32_t>(data[2]) << 16) |
           (static_cast<std::uint32_t>(data[3]) << 24);
}

[[nodiscard]] std::size_t align_up(std::size_t value, std::size_t alignment) noexcept {
    return (value + alignment - 1u) & ~(alignment - 1u);
}

[[nodiscard]] std::uint32_t expand5(std::uint32_t value) noexcept {
    return (value << 3) | (value >> 2);
}

[[nodiscard]] std::uint32_t expand6(std::uint32_t value) noexcept {
    return (value << 2) | (value >> 4);
}

// Vertex colour formats pack red in the low bits, exactly as the hardware does:
// 565 keeps red in bits 0-4, green in 5-10 and blue in 11-15. Every decoder
// returns the internal 0xAARRGGBB word.
[[nodiscard]] std::uint32_t decode_5650(std::uint32_t raw) noexcept {
    const std::uint32_t r = expand5(raw & 0x1Fu);
    const std::uint32_t g = expand6((raw >> 5) & 0x3Fu);
    const std::uint32_t b = expand5((raw >> 11) & 0x1Fu);
    return 0xFF000000u | (r << 16) | (g << 8) | b;
}

[[nodiscard]] std::uint32_t decode_5551(std::uint32_t raw) noexcept {
    const std::uint32_t r = expand5(raw & 0x1Fu);
    const std::uint32_t g = expand5((raw >> 5) & 0x1Fu);
    const std::uint32_t b = expand5((raw >> 10) & 0x1Fu);
    const std::uint32_t a = ((raw >> 15) & 1u) != 0u ? 0xFFu : 0x00u;
    return (a << 24) | (r << 16) | (g << 8) | b;
}

[[nodiscard]] std::uint32_t decode_4444(std::uint32_t raw) noexcept {
    const std::uint32_t r = raw & 0xFu;
    const std::uint32_t g = (raw >> 4) & 0xFu;
    const std::uint32_t b = (raw >> 8) & 0xFu;
    const std::uint32_t a = (raw >> 12) & 0xFu;
    return ((a * 17u) << 24) | ((r * 17u) << 16) | ((g * 17u) << 8) | (b * 17u);
}

// A vertex 8888 colour is stored as 0xAABBGGRR and keeps its own alpha; nothing
// is forced opaque.
[[nodiscard]] std::uint32_t decode_8888(std::uint32_t raw) noexcept {
    const std::uint32_t a = (raw >> 24) & 0xFFu;
    const std::uint32_t b = (raw >> 16) & 0xFFu;
    const std::uint32_t g = (raw >> 8) & 0xFFu;
    const std::uint32_t r = raw & 0xFFu;
    return (a << 24) | (r << 16) | (g << 8) | b;
}

[[nodiscard]] float channel(std::uint32_t argb, int shift) noexcept {
    return static_cast<float>((argb >> shift) & 0xFFu);
}

[[nodiscard]] std::uint32_t pack_channels(float r, float g, float b, float a) noexcept {
    const auto to8 = [](float value) {
        if (value < 0.0f) value = 0.0f;
        if (value > 255.0f) value = 255.0f;
        return static_cast<std::uint32_t>(value + 0.5f);
    };
    return (to8(a) << 24) | (to8(r) << 16) | (to8(g) << 8) | to8(b);
}

[[nodiscard]] std::size_t attribute_size(std::uint8_t format, bool position) noexcept {
    switch (format) {
    case 1: return position ? 3u : 3u;
    case 2: return 6u;
    case 3: return 12u;
    default: return 0u;
    }
}

// Decodes one sub-vertex (one morph target) into \`out\`.
void decode_single(const GeVertexLayoutInfo& layout,
                   const std::uint8_t* data,
                   GeVertex& out) noexcept {
    switch (layout.weight_format) {
    case 1:
        for (std::uint8_t i = 0; i < layout.weight_count; ++i) {
            out.weights[i] = static_cast<float>(data[layout.weight_offset + i]) / 128.0f;
        }
        break;
    case 2:
        for (std::uint8_t i = 0; i < layout.weight_count; ++i) {
            out.weights[i] =
                static_cast<float>(read_u16(data + layout.weight_offset + i * 2u)) / 32768.0f;
        }
        break;
    case 3:
        for (std::uint8_t i = 0; i < layout.weight_count; ++i) {
            out.weights[i] = read_float(data + layout.weight_offset + i * 4u);
        }
        break;
    default:
        break;
    }

    switch (layout.tc_format) {
    case 1: {
        const std::uint8_t* tc = data + layout.tc_offset;
        out.texture[0] = static_cast<float>(tc[0]) / 128.0f;
        out.texture[1] = static_cast<float>(tc[1]) / 128.0f;
        break;
    }
    case 2: {
        const std::uint8_t* tc = data + layout.tc_offset;
        out.texture[0] = static_cast<float>(static_cast<std::int16_t>(read_u16(tc))) / 32768.0f;
        out.texture[1] = static_cast<float>(static_cast<std::int16_t>(read_u16(tc + 2u))) / 32768.0f;
        break;
    }
    case 3: {
        const std::uint8_t* tc = data + layout.tc_offset;
        out.texture[0] = read_float(tc);
        out.texture[1] = read_float(tc + 4u);
        break;
    }
    default:
        break;
    }

    switch (layout.color_format) {
    case 4: out.color = decode_5650(read_u16(data + layout.color_offset)); break;
    case 5: out.color = decode_5551(read_u16(data + layout.color_offset)); break;
    case 6: out.color = decode_4444(read_u16(data + layout.color_offset)); break;
    case 7: out.color = decode_8888(read_u32(data + layout.color_offset)); break;
    default: break;
    }

    switch (layout.normal_format) {
    case 1: {
        const std::uint8_t* n = data + layout.normal_offset;
        out.normal[0] = static_cast<float>(static_cast<std::int8_t>(n[0])) / 127.0f;
        out.normal[1] = static_cast<float>(static_cast<std::int8_t>(n[1])) / 127.0f;
        out.normal[2] = static_cast<float>(static_cast<std::int8_t>(n[2])) / 127.0f;
        break;
    }
    case 2: {
        const std::uint8_t* n = data + layout.normal_offset;
        out.normal[0] = static_cast<float>(static_cast<std::int16_t>(read_u16(n))) / 32767.0f;
        out.normal[1] = static_cast<float>(static_cast<std::int16_t>(read_u16(n + 2u))) / 32767.0f;
        out.normal[2] = static_cast<float>(static_cast<std::int16_t>(read_u16(n + 4u))) / 32767.0f;
        break;
    }
    case 3: {
        const std::uint8_t* n = data + layout.normal_offset;
        out.normal[0] = read_float(n);
        out.normal[1] = read_float(n + 4u);
        out.normal[2] = read_float(n + 8u);
        break;
    }
    default: break;
    }

    const std::uint8_t* p = data + layout.position_offset;
    switch (layout.position_format) {
    case 1:
        out.position[0] = static_cast<float>(static_cast<std::int8_t>(p[0])) / 16.0f;
        out.position[1] = static_cast<float>(static_cast<std::int8_t>(p[1])) / 16.0f;
        out.position[2] = static_cast<float>(static_cast<std::int8_t>(p[2])) / 16.0f;
        break;
    case 2:
        out.position[0] = fixed12_4(static_cast<std::int16_t>(read_u16(p)));
        out.position[1] = fixed12_4(static_cast<std::int16_t>(read_u16(p + 2u)));
        out.position[2] = fixed12_4(static_cast<std::int16_t>(read_u16(p + 4u)));
        break;
    case 3:
        out.position[0] = read_float(p);
        out.position[1] = read_float(p + 4u);
        out.position[2] = read_float(p + 8u);
        break;
    default:
        break;
    }
}

} // namespace

GeVertexLayoutInfo ge_vertex_layout(std::uint32_t vertex_type) noexcept {
    GeVertexLayoutInfo info{};
    info.through = (vertex_type & kThrough) != 0;
    info.position_format = static_cast<std::uint8_t>((vertex_type & kPositionMask) >> 7);
    info.normal_format = static_cast<std::uint8_t>((vertex_type & kNormalMask) >> 5);
    info.color_format = static_cast<std::uint8_t>((vertex_type & kColorMask) >> 2);
    info.tc_format = static_cast<std::uint8_t>(vertex_type & kTexCoordMask);
    info.weight_format = static_cast<std::uint8_t>((vertex_type & kWeightMask) >> 9);
    info.morph_count = static_cast<std::uint8_t>(((vertex_type & kMorphCountMask) >> 18) + 1u);
    info.weight_count = info.weight_format != 0
                            ? static_cast<std::uint8_t>(((vertex_type & kWeightCountMask) >> 14) + 1u)
                            : 0u;

    if (info.position_format == 0) return info;

    std::size_t offset = 0;
    std::size_t biggest = 1;

        const auto place = [&](std::uint8_t /*format*/, std::size_t size, std::size_t alignment,
                               std::size_t* slot) {
        if (size == 0) return;
        offset = align_up(offset, alignment);
        *slot = offset;
        offset += size;
        if (alignment > biggest) biggest = alignment;
    };

    // Hardware order: weights, texture coordinates, colour, normal, position.
    if (info.weight_count != 0) {
        const std::size_t unit = info.weight_format == 3 ? 4u : (info.weight_format == 2 ? 2u : 1u);
        const std::size_t alignment = info.weight_format == 3 ? 4u : (info.weight_format == 2 ? 2u : 1u);
        place(info.weight_format, unit * info.weight_count, alignment, &info.weight_offset);
    }
    if (info.tc_format != 0) {
        const std::size_t size = info.tc_format == 3 ? 8u : (info.tc_format == 2 ? 4u : 2u);
        const std::size_t alignment = info.tc_format == 3 ? 4u : (info.tc_format == 2 ? 2u : 1u);
        place(info.tc_format, size, alignment, &info.tc_offset);
    }
    if (info.color_format >= 4) {
        const std::size_t size = info.color_format == 7 ? 4u : 2u;
        place(info.color_format, size, size, &info.color_offset);
    }
    if (info.normal_format != 0) {
        const std::size_t size = attribute_size(info.normal_format, false);
        const std::size_t alignment = info.normal_format == 3 ? 4u : (info.normal_format == 2 ? 2u : 1u);
        place(info.normal_format, size, alignment, &info.normal_offset);
    }
    if (info.position_format != 0) {
        const std::size_t size = attribute_size(info.position_format, true);
        const std::size_t alignment =
            info.position_format == 3 ? 4u : (info.position_format == 2 ? 2u : 1u);
        place(info.position_format, size, alignment, &info.position_offset);
    }

    info.single_stride = align_up(offset, biggest);
    info.stride = info.single_stride * info.morph_count;
    info.supported = true;
    return info;
}

GeIndexType ge_index_type(std::uint32_t vertex_type) noexcept {
    switch (vertex_type & kIndexMask) {
    case kIndex8Bit: return GeIndexType::U8;
    case kIndex16Bit: return GeIndexType::U16;
    default: return GeIndexType::None;
    }
}

bool ge_vertex_is_through(std::uint32_t vertex_type) noexcept {
    return (vertex_type & kThrough) != 0;
}

GeVertexLayout ge_decode_vertex(const GeVertexLayoutInfo& layout,
                                const std::uint8_t* data,
                                std::size_t available,
                                const float morph_weights[8],
                                GeVertex& out) noexcept {
    if (!layout.supported || layout.stride == 0 || available < layout.stride) {
        return GeVertexLayout::Unsupported;
    }

    out = GeVertex{};
    out.weight_count = layout.weight_count;

    if (layout.morph_count == 1) {
        decode_single(layout, data, out);
        return GeVertexLayout::Supported;
    }

    float position[3]{};
    float normal[3]{};
    float texture[2]{};
    float color[4]{};

    for (std::uint8_t target = 0; target < layout.morph_count; ++target) {
        const float weight = morph_weights != nullptr ? morph_weights[target] : 0.0f;
        if (weight == 0.0f) continue;

        GeVertex sub{};
        decode_single(layout, data + static_cast<std::size_t>(target) * layout.single_stride, sub);

        for (int i = 0; i < 3; ++i) {
            position[i] += sub.position[i] * weight;
            normal[i] += sub.normal[i] * weight;
        }
        texture[0] += sub.texture[0] * weight;
        texture[1] += sub.texture[1] * weight;
        color[0] += channel(sub.color, 24) * weight;
        color[1] += channel(sub.color, 16) * weight;
        color[2] += channel(sub.color, 8) * weight;
        color[3] += channel(sub.color, 0) * weight;
    }

    for (int i = 0; i < 3; ++i) {
        out.position[i] = position[i];
        out.normal[i] = normal[i];
    }
    out.texture[0] = texture[0];
    out.texture[1] = texture[1];
    out.color = pack_channels(color[0], color[1], color[2], color[3]);
    return GeVertexLayout::Supported;
}

} // namespace vr::psp
