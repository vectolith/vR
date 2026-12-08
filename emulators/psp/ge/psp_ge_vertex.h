#pragma once

#include <cstddef>
#include <cstdint>

namespace vr::psp {

// A decoded GE vertex in screen space. Positions arrive from the GE as 12.4
// fixed point and are converted to pixels; offsets are applied by the command
// processor, not here.
struct GeVertex {
    float position[3]{0.0f, 0.0f, 0.0f};
    float texture[2]{0.0f, 0.0f};
    std::uint32_t color{0xFFFFFFFFu};
};

enum class GeVertexLayout : std::uint8_t { Supported, Unsupported };

// Number of 32-bit words occupied by one vertex for the given VTYPE value, or 0
// when the layout uses a feature this backend cannot decode yet (lighting
// normals, morph targets, bone weights, indexed vertices).
[[nodiscard]] std::size_t ge_vertex_word_count(std::uint32_t vertex_type) noexcept;

[[nodiscard]] GeVertexLayout ge_decode_vertex(std::uint32_t vertex_type,
                                              const std::uint32_t* words,
                                              std::size_t word_count,
                                              GeVertex& out) noexcept;

} // namespace vr::psp
