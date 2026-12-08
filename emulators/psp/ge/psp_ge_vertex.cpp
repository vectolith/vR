#include "psp_ge_vertex.h"

#include <cstring>

namespace vr::psp {
namespace {

// VTYPE bits.
constexpr std::uint32_t kTexFormat0 = 1u << 0;
constexpr std::uint32_t kTexFormat1 = 1u << 1;
constexpr std::uint32_t kColorFormat0 = 1u << 2;
constexpr std::uint32_t kColorFormat1 = 1u << 3;
constexpr std::uint32_t kNormalFormat = 1u << 4;
constexpr std::uint32_t kPositionFormat = 1u << 5;
constexpr std::uint32_t kBoneWeightShift = 6;
constexpr std::uint32_t kBoneWeightMask = 0x7u << kBoneWeightShift;
constexpr std::uint32_t kHasTexCoord = 1u << 9;
constexpr std::uint32_t kHasColor = 1u << 10;
constexpr std::uint32_t kHasNormal = 1u << 11;
constexpr std::uint32_t kPosition3D = 1u << 12;
constexpr std::uint32_t kMorphEnable = 1u << 14;

[[nodiscard]] float fixed12_4(std::int16_t value) noexcept {
    return static_cast<float>(value) / 16.0f;
}

[[nodiscard]] float read_float(std::uint32_t word) noexcept {
    float value = 0.0f;
    std::memcpy(&value, &word, sizeof(value));
    return value;
}

[[nodiscard]] std::uint32_t expand5(std::uint32_t value) noexcept {
    return (value << 3) | (value >> 2);
}

[[nodiscard]] std::uint32_t expand6(std::uint32_t value) noexcept {
    return (value << 2) | (value >> 4);
}

[[nodiscard]] std::uint32_t decode_5650(std::uint32_t raw) noexcept {
    const std::uint32_t r = expand5((raw >> 11) & 0x1Fu);
    const std::uint32_t g = expand6((raw >> 5) & 0x3Fu);
    const std::uint32_t b = expand5(raw & 0x1Fu);
    return 0xFF000000u | (r << 16) | (g << 8) | b;
}

[[nodiscard]] std::uint32_t decode_5551(std::uint32_t raw) noexcept {
    const std::uint32_t r = expand5((raw >> 11) & 0x1Fu);
    const std::uint32_t g = expand5((raw >> 6) & 0x1Fu);
    const std::uint32_t b = expand5((raw >> 1) & 0x1Fu);
    const std::uint32_t a = (raw & 1u) != 0 ? 0xFFu : 0x00u;
    return (a << 24) | (r << 16) | (g << 8) | b;
}

[[nodiscard]] std::uint32_t decode_4444(std::uint32_t raw) noexcept {
    const std::uint32_t r = (raw >> 12) & 0xFu;
    const std::uint32_t g = (raw >> 8) & 0xFu;
    const std::uint32_t b = (raw >> 4) & 0xFu;
    const std::uint32_t a = raw & 0xFu;
    return ((a * 17u) << 24) | ((r * 17u) << 16) | ((g * 17u) << 8) | (b * 17u);
}

} // namespace

std::size_t ge_vertex_word_count(std::uint32_t vertex_type) noexcept {
    // Unsupported features: morph, bone weights, normals (lighting).
    if ((vertex_type & kMorphEnable) != 0) return 0;
    if ((vertex_type & kBoneWeightMask) != 0) return 0;
    if ((vertex_type & kHasNormal) != 0) return 0;

    std::size_t words = 0;

    if ((vertex_type & kHasTexCoord) != 0) {
        const bool wide = (vertex_type & kTexFormat1) != 0;
        words += (wide || (vertex_type & kTexFormat0) != 0) ? 2u : 1u;
    }
    if ((vertex_type & kHasColor) != 0) words += 1u;

    if ((vertex_type & kPositionFormat) != 0) {
        words += (vertex_type & kPosition3D) != 0 ? 3u : 2u;
    } else {
        words += (vertex_type & kPosition3D) != 0 ? 2u : 1u;
    }
    return words;
}

GeVertexLayout ge_decode_vertex(std::uint32_t vertex_type,
                               const std::uint32_t* words,
                               std::size_t word_count,
                               GeVertex& out) noexcept {
    const std::size_t needed = ge_vertex_word_count(vertex_type);
    if (needed == 0 || word_count < needed) return GeVertexLayout::Unsupported;

    std::size_t index = 0;
    out = GeVertex{};

    if ((vertex_type & kHasTexCoord) != 0) {
        const bool wide = (vertex_type & kTexFormat1) != 0;
        if (wide) {
            out.texture[0] = read_float(words[index]);
            out.texture[1] = read_float(words[index + 1]);
            index += 2;
        } else if ((vertex_type & kTexFormat0) != 0) {
            const std::uint32_t word = words[index++];
            out.texture[0] = static_cast<float>(word & 0xFFFFu) / 32768.0f;
            out.texture[1] = static_cast<float>((word >> 16) & 0xFFFFu) / 32768.0f;
        } else {
            const std::uint32_t word = words[index++];
            out.texture[0] = static_cast<float>(word & 0xFFu) / 128.0f;
            out.texture[1] = static_cast<float>((word >> 8) & 0xFFu) / 128.0f;
        }
    }

    if ((vertex_type & kHasColor) != 0) {
        const std::uint32_t raw = words[index++];
        if ((vertex_type & kColorFormat1) != 0) {
            out.color = decode_4444(raw);
        } else if ((vertex_type & kColorFormat0) != 0) {
            out.color = decode_5551(raw);
        } else {
            out.color = decode_5650(raw);
        }
    }

    if ((vertex_type & kPositionFormat) != 0) {
        const bool three_d = (vertex_type & kPosition3D) != 0;
        out.position[0] = read_float(words[index]);
        out.position[1] = read_float(words[index + 1]);
        out.position[2] = three_d ? read_float(words[index + 2]) : 0.0f;
        index += three_d ? 3u : 2u;
    } else {
        const std::uint32_t first = words[index++];
        out.position[0] = fixed12_4(static_cast<std::int16_t>(first & 0xFFFFu));
        out.position[1] = fixed12_4(static_cast<std::int16_t>((first >> 16) & 0xFFFFu));
        if ((vertex_type & kPosition3D) != 0) {
            out.position[2] = fixed12_4(static_cast<std::int16_t>(words[index++] & 0xFFFFu));
        }
    }

    return GeVertexLayout::Supported;
}

} // namespace vr::psp
