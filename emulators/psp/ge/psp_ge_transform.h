#pragma once

#include <cstdint>

namespace vr::psp {

// A 4x3 matrix exactly as the GE stores one: four rows of three coefficients.
// Vectors are row vectors, so rows 0-2 hold the linear part and row 3 holds the
// translation.
struct GeMatrix {
    float m[4][3]{{0.0f, 0.0f, 0.0f},
                  {0.0f, 0.0f, 0.0f},
                  {0.0f, 0.0f, 0.0f},
                  {0.0f, 0.0f, 0.0f}};
};

[[nodiscard]] GeMatrix ge_matrix_identity() noexcept;

// Composition: the returned matrix applies "right" first, then "left".
[[nodiscard]] GeMatrix ge_matrix_multiply(const GeMatrix& left, const GeMatrix& right) noexcept;

// out = in * matrix (row vector convention), including the translation row.
void ge_matrix_apply(const GeMatrix& matrix, const float in[3], float out[3]) noexcept;

enum class GeMatrixSlot : std::uint8_t { World = 0, View = 1, Projection = 2, Texture = 3 };

struct GeTransformState {
    GeMatrix world{ge_matrix_identity()};
    GeMatrix view{ge_matrix_identity()};
    GeMatrix projection{ge_matrix_identity()};
    GeMatrix texture{ge_matrix_identity()};

    std::uint32_t world_number{0};
    std::uint32_t view_number{0};
    std::uint32_t projection_number{0};
    std::uint32_t texture_number{0};

    // Viewport values arrive as GE float registers holding 12.4 fixed point: a
    // scale of 2048 means 128 pixels.
    float viewport_scale[3]{0.0f, 0.0f, 1.0f};
    float viewport_center[3]{0.0f, 0.0f, 0.0f};

    std::int16_t offset_x{0};
    std::int16_t offset_y{0};

    bool projection_loaded{false};

    // Bone matrices stream in through BONEMATRIXNUMBER/BONEMATRIXDATA, twelve
    // 24-bit float words per 4x3 matrix, in the same row-major order as the
    // world/view/projection matrices. Skinning weights address them in upload
    // order, starting at index 0.
    static constexpr std::size_t kMaxBones = 8;
    GeMatrix bones[kMaxBones]{};
    std::uint32_t bone_count{0};
    std::uint32_t bone_cursor{0};

    void write_bone(float value) noexcept;
    void reset_bones() noexcept;

    // Blends the bone matrices selected by a vertex's weights. Returns false when
    // the vertex carries no usable weights, in which case the caller should use
    // the world matrix alone.
    [[nodiscard]] bool skin_matrix(const float weights[8], std::uint8_t weight_count,
                                   GeMatrix& out) const noexcept;

    // Matrices stream in one 24-bit float word per command, twelve words per
    // 4x3 matrix, row-major.
    void write_matrix(GeMatrixSlot slot, std::uint32_t word24) noexcept;
    void reset_matrix(GeMatrixSlot slot) noexcept;

private:
    std::uint32_t cursor_[4]{0, 0, 0, 0};
};

// Projects a model-space point to screen pixels (12.4 fixed point divided down to
// pixels, matching the viewport registers). Returns false when the point is at or
// behind the eye.
// Camera position in world space, recovered from the view matrix.
void ge_eye_position(const GeTransformState& transform, float out[3]) noexcept;

[[nodiscard]] bool ge_transform_project(const GeTransformState& transform,
                                        const float model[3],
                                        float screen[3]) noexcept;

} // namespace vr::psp
