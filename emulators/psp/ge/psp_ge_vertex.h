#pragma once

#include <cstddef>
#include <cstdint>

namespace vr::psp {

// A decoded GE vertex. Positions are 12.4 fixed point screen pixels for
// through-mode vertices, and model-space floats for transformed vertices that
// the transform unit projects.
    struct GeVertex {
        float position[3]{0.0f, 0.0f, 0.0f};
        float normal[3]{0.0f, 0.0f, 1.0f};
        float texture[2]{0.0f, 0.0f};
        std::uint32_t color{0xFFFFFFFFu};
    };

enum class GeVertexLayout : std::uint8_t { Supported, Unsupported };

enum class GeIndexType : std::uint8_t { None, U8, U16 };

// VTYPE bits, matching the hardware layout used by PPSSPP's ge_constants.h.
enum GeVertexBits : std::uint32_t {
    kTexCoordMask = 0x3u << 0,
    kTexCoord8Bit = 1u << 0,
    kTexCoord16Bit = 2u << 0,
    kTexCoordFloat = 3u << 0,

    kColorMask = 0x7u << 2,
    kColor565 = 4u << 2,
    kColor5551 = 5u << 2,
    kColor4444 = 6u << 2,
    kColor8888 = 7u << 2,

    kNormalMask = 0x3u << 5,
    kNormal8Bit = 1u << 5,
    kNormal16Bit = 2u << 5,
    kNormalFloat = 3u << 5,

    kPositionMask = 0x3u << 7,
    kPosition8Bit = 1u << 7,
    kPosition16Bit = 2u << 7,
    kPositionFloat = 3u << 7,

    kWeightMask = 0x3u << 9,
    kWeight8Bit = 1u << 9,
    kWeight16Bit = 2u << 9,
    kWeightFloat = 3u << 9,
    kIndexMask = 0x3u << 11,
    kIndex8Bit = 1u << 11,
    kIndex16Bit = 2u << 11,
    kWeightCountMask = 0x7u << 14,
    kMorphCountMask = 0x7u << 18,
    kThrough = 1u << 23
};

    // Words one vertex occupies in a vertex array, or 0 when the layout needs a
    // feature this backend does not decode (skinning, morph targets). Normals are
    // decoded as their own whole words: eight-bit normals occupy one word even
    // where the hardware would pack them alongside other eight-bit fields.
[[nodiscard]] std::size_t ge_vertex_word_count(std::uint32_t vertex_type) noexcept;

[[nodiscard]] GeIndexType ge_index_type(std::uint32_t vertex_type) noexcept;

// True when VTYPE says positions are already in screen space.
[[nodiscard]] bool ge_vertex_is_through(std::uint32_t vertex_type) noexcept;

[[nodiscard]] GeVertexLayout ge_decode_vertex(std::uint32_t vertex_type,
                                              const std::uint32_t* words,
                                              std::size_t word_count,
                                              GeVertex& out) noexcept;

} // namespace vr::psp
