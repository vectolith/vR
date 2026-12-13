#include "psp_ge_vertex.h"

#include <cstring>

namespace vr::psp {
namespace {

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
    if ((vertex_type & kMorphCountMask) != 0) return 0;
    if ((vertex_type & kWeightCountMask) != 0) return 0;
    if ((vertex_type & kWeightMask) != 0) return 0;
    if ((vertex_type & kPositionMask) == 0) return 0;

    std::size_t normal_words = 0;
    switch (vertex_type & kNormalMask) {
    case kNormalFloat: normal_words = 3u; break;
    case kNormal16Bit: normal_words = 2u; break;
    case kNormal8Bit: normal_words = 1u; break;
    default: break; // no normals
    }
    if (normal_words != 0 && (vertex_type & kThrough) != 0) return 0;

    std::size_t words = 0;

    switch (vertex_type & kTexCoordMask) {
    case kTexCoordFloat: words += 2u; break;
    case kTexCoord16Bit: words += 1u; break;
    case kTexCoord8Bit: words += 1u; break;
    default: break; // no texture coordinates
    }

    if ((vertex_type & kColorMask) != 0) words += 1u;

    words += normal_words;

    switch (vertex_type & kPositionMask) {
    case kPositionFloat: words += 3u; break;
    case kPosition16Bit: words += 2u; break;
    case kPosition8Bit: words += 1u; break;
    default: return 0;
    }

    return words;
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

GeVertexLayout ge_decode_vertex(std::uint32_t vertex_type,
                               const std::uint32_t* words,
                               std::size_t word_count,
                               GeVertex& out) noexcept {
    const std::size_t needed = ge_vertex_word_count(vertex_type);
    if (needed == 0 || word_count < needed) return GeVertexLayout::Unsupported;

    std::size_t index = 0;
    out = GeVertex{};

    switch (vertex_type & kTexCoordMask) {
    case kTexCoordFloat:
        out.texture[0] = read_float(words[index]);
        out.texture[1] = read_float(words[index + 1]);
        index += 2;
        break;
    case kTexCoord16Bit: {
        const std::uint32_t word = words[index++];
        out.texture[0] = static_cast<float>(static_cast<std::int16_t>(word & 0xFFFFu)) / 32768.0f;
        out.texture[1] = static_cast<float>(static_cast<std::int16_t>((word >> 16) & 0xFFFFu)) / 32768.0f;
        break;
    }
    case kTexCoord8Bit: {
        const std::uint32_t word = words[index++];
        // 8-bit texture coordinates are unsigned, spanning 0..2 texture widths.
        out.texture[0] = static_cast<float>(word & 0xFFu) / 128.0f;
        out.texture[1] = static_cast<float>((word >> 8) & 0xFFu) / 128.0f;
        break;
    }
    default: break;
    }

    switch (vertex_type & kColorMask) {
    case kColor8888: out.color = words[index++] | 0xFF000000u; break;
    case kColor4444: out.color = decode_4444(words[index++]); break;
    case kColor5551: out.color = decode_5551(words[index++]); break;
    case kColor565: out.color = decode_5650(words[index++]); break;
    default: break;
    }

    switch (vertex_type & kNormalMask) {
    case kNormalFloat:
        out.normal[0] = read_float(words[index]);
        out.normal[1] = read_float(words[index + 1]);
        out.normal[2] = read_float(words[index + 2]);
        index += 3;
        break;
    case kNormal16Bit: {
        const std::uint32_t low = words[index++];
        const std::uint32_t high = words[index++];
        out.normal[0] = static_cast<float>(static_cast<std::int16_t>(low & 0xFFFFu)) / 32767.0f;
        out.normal[1] = static_cast<float>(static_cast<std::int16_t>((low >> 16) & 0xFFFFu)) / 32767.0f;
        out.normal[2] = static_cast<float>(static_cast<std::int16_t>(high & 0xFFFFu)) / 32767.0f;
        break;
    }
    case kNormal8Bit: {
        const std::uint32_t word = words[index++];
        out.normal[0] = static_cast<float>(static_cast<std::int8_t>(word & 0xFFu)) / 127.0f;
        out.normal[1] = static_cast<float>(static_cast<std::int8_t>((word >> 8) & 0xFFu)) / 127.0f;
        out.normal[2] = static_cast<float>(static_cast<std::int8_t>((word >> 16) & 0xFFu)) / 127.0f;
        break;
    }
    default: break;
    }

    switch (vertex_type & kPositionMask) {
    case kPositionFloat:
        out.position[0] = read_float(words[index]);
        out.position[1] = read_float(words[index + 1]);
        out.position[2] = read_float(words[index + 2]);
        break;
    case kPosition16Bit: {
        const std::uint32_t low = words[index];
        const std::uint32_t high = words[index + 1];
        out.position[0] = fixed12_4(static_cast<std::int16_t>(low & 0xFFFFu));
        out.position[1] = fixed12_4(static_cast<std::int16_t>((low >> 16) & 0xFFFFu));
        out.position[2] = fixed12_4(static_cast<std::int16_t>(high & 0xFFFFu));
        break;
    }
    case kPosition8Bit: {
        const std::uint32_t word = words[index];
        out.position[0] = static_cast<float>(static_cast<std::int8_t>(word & 0xFFu)) / 16.0f;
        out.position[1] = static_cast<float>(static_cast<std::int8_t>((word >> 8) & 0xFFu)) / 16.0f;
        out.position[2] = static_cast<float>(static_cast<std::int8_t>((word >> 16) & 0xFFu)) / 16.0f;
        break;
    }
    default: return GeVertexLayout::Unsupported;
    }

    return GeVertexLayout::Supported;
}

} // namespace vr::psp
