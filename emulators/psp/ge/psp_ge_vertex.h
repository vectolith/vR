#pragma once

#include <cstddef>
#include <cstdint>

namespace vr::psp {

// A decoded GE vertex. Positions are 12.4 fixed point screen pixels for
// through-mode vertices, and model-space floats for transformed vertices that
// the transform unit projects. Skinning weights are normalised 0..1 and apply
// to the bone matrices in upload order.
struct GeVertex {
    float position[3]{0.0f, 0.0f, 0.0f};
    float normal[3]{0.0f, 0.0f, 1.0f};
    float texture[2]{0.0f, 0.0f};
    std::uint32_t color{0xFFFFFFFFu};
    float weights[8]{};
    std::uint8_t weight_count{0};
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

// Byte layout of one vertex array record. Fields are laid out in hardware order
// (weights, texture coordinates, colour, normal, position), each aligned to its
// own size, and the record is padded to the largest alignment. With morph
// targets the record holds \`morph_count\` complete vertices back to back, so
// \`stride\` is \`single_stride * morph_count\`.
struct GeVertexLayoutInfo {
    bool supported{false};
    bool through{false};
    std::uint8_t morph_count{1};
    std::uint8_t weight_count{0};

    std::size_t single_stride{0};
    std::size_t stride{0};

    std::size_t weight_offset{0};
    std::size_t tc_offset{0};
    std::size_t color_offset{0};
    std::size_t normal_offset{0};
    std::size_t position_offset{0};

    std::uint8_t weight_format{0};
    std::uint8_t tc_format{0};
    std::uint8_t color_format{0};
    std::uint8_t normal_format{0};
    std::uint8_t position_format{0};
};

[[nodiscard]] GeVertexLayoutInfo ge_vertex_layout(std::uint32_t vertex_type) noexcept;

[[nodiscard]] GeIndexType ge_index_type(std::uint32_t vertex_type) noexcept;

// True when VTYPE says positions are already in screen space.
[[nodiscard]] bool ge_vertex_is_through(std::uint32_t vertex_type) noexcept;

// Decodes one vertex record of \`layout.stride\` bytes. With morph targets the
// sub-vertices are blended with \`morph_weights\`, exactly as the transform unit
// does. \`available\` is the number of bytes readable at \`data\`.
[[nodiscard]] GeVertexLayout ge_decode_vertex(const GeVertexLayoutInfo& layout,
                                              const std::uint8_t* data,
                                              std::size_t available,
                                              const float morph_weights[8],
                                              GeVertex& out) noexcept;

} // namespace vr::psp
