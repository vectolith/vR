#include "psp_ge_transform.h"

#include <cmath>

#include "psp_ge_registers.h"

namespace vr::psp {

GeMatrix ge_matrix_identity() noexcept {
    GeMatrix matrix;
    matrix.m[0][0] = 1.0f;
    matrix.m[1][1] = 1.0f;
    matrix.m[2][2] = 1.0f;
    return matrix;
}

GeMatrix ge_matrix_multiply(const GeMatrix& left, const GeMatrix& right) noexcept {
    // Row vectors: right is applied first, so this is right * left.
    GeMatrix out;
    for (int row = 0; row < 3; ++row) {
        for (int column = 0; column < 3; ++column) {
            out.m[row][column] = right.m[row][0] * left.m[0][column] +
                                 right.m[row][1] * left.m[1][column] +
                                 right.m[row][2] * left.m[2][column];
        }
    }
    for (int column = 0; column < 3; ++column) {
        out.m[3][column] = right.m[3][0] * left.m[0][column] +
                           right.m[3][1] * left.m[1][column] +
                           right.m[3][2] * left.m[2][column] + left.m[3][column];
    }
    return out;
}

void ge_matrix_apply(const GeMatrix& matrix, const float in[3], float out[3]) noexcept {
    for (int column = 0; column < 3; ++column) {
        out[column] = in[0] * matrix.m[0][column] + in[1] * matrix.m[1][column] +
                      in[2] * matrix.m[2][column] + matrix.m[3][column];
    }
}

void GeTransformState::write_matrix(GeMatrixSlot slot, std::uint32_t word24) noexcept {
    GeMatrix* target = nullptr;
    switch (slot) {
    case GeMatrixSlot::World: target = &world; break;
    case GeMatrixSlot::View: target = &view; break;
    case GeMatrixSlot::Projection: target = &projection; break;
    case GeMatrixSlot::Texture: target = &texture; break;
    default: return;
    }

    const std::uint32_t index = static_cast<std::uint32_t>(slot);
    const std::uint32_t cursor = cursor_[index] % 12u;
    target->m[cursor / 3u][cursor % 3u] = ge_float24(word24 & 0xFFFFFFu);
    const std::uint32_t next = (cursor + 1u) % 12u;
    cursor_[index] = next;

    if (slot == GeMatrixSlot::Projection && next == 0u) projection_loaded = true;
}

void GeTransformState::reset_matrix(GeMatrixSlot slot) noexcept {
    const std::uint32_t index = static_cast<std::uint32_t>(slot);
    cursor_[index] = 0;
    switch (slot) {
    case GeMatrixSlot::World: world = ge_matrix_identity(); break;
    case GeMatrixSlot::View: view = ge_matrix_identity(); break;
    case GeMatrixSlot::Projection:
        projection = ge_matrix_identity();
        projection_loaded = false;
        break;
    case GeMatrixSlot::Texture: texture = ge_matrix_identity(); break;
    default: break;
    }
}

void GeTransformState::write_bone(float value) noexcept {
    if (bone_count >= kMaxBones) {
        bone_count = 0;
    }
    bones[bone_count].m[bone_cursor / 3u][bone_cursor % 3u] = value;
    ++bone_cursor;
    if (bone_cursor == 12u) {
        bone_cursor = 0;
        ++bone_count;
        if (bone_count >= kMaxBones) bone_count = 0;
    }
}

void GeTransformState::reset_bones() noexcept {
    for (GeMatrix& bone : bones) bone = ge_matrix_identity();
    bone_count = 0;
    bone_cursor = 0;
}

bool GeTransformState::skin_matrix(const float weights[8], std::uint8_t weight_count,
                                   GeMatrix& out) const noexcept {
    if (weights == nullptr || weight_count == 0) return false;

    out = GeMatrix{};
    float total = 0.0f;
    for (std::uint8_t i = 0; i < weight_count && i < kMaxBones; ++i) {
        const float weight = weights[i];
        if (weight == 0.0f) continue;
        total += weight;
        for (int row = 0; row < 4; ++row) {
            for (int column = 0; column < 3; ++column) {
                out.m[row][column] += weight * bones[i].m[row][column];
            }
        }
    }
    if (total == 0.0f) return false;
    return true;
}

void ge_eye_position(const GeTransformState& transform, float out[3]) noexcept {
    const GeMatrix& view = transform.view;
    const float a = view.m[0][0], b = view.m[0][1], c = view.m[0][2];
    const float d = view.m[1][0], e = view.m[1][1], f = view.m[1][2];
    const float g = view.m[2][0], h = view.m[2][1], i = view.m[2][2];
    const float t0 = view.m[3][0], t1 = view.m[3][1], t2 = view.m[3][2];

    const float det = a * (e * i - f * h) - b * (d * i - f * g) + c * (d * h - e * g);
    if (det == 0.0f) {
        out[0] = 0.0f;
        out[1] = 0.0f;
        out[2] = 0.0f;
        return;
    }
    const float inv = 1.0f / det;

    // Inverse of the linear part, then the eye is minus the translation through it.
    const float i00 = (e * i - f * h) * inv;
    const float i01 = (c * h - b * i) * inv;
    const float i02 = (b * f - c * e) * inv;
    const float i10 = (f * g - d * i) * inv;
    const float i11 = (a * i - c * g) * inv;
    const float i12 = (c * d - a * f) * inv;
    const float i20 = (d * h - e * g) * inv;
    const float i21 = (b * g - a * h) * inv;
    const float i22 = (a * e - b * d) * inv;

    out[0] = -(t0 * i00 + t1 * i10 + t2 * i20);
    out[1] = -(t0 * i01 + t1 * i11 + t2 * i21);
    out[2] = -(t0 * i02 + t1 * i12 + t2 * i22);
}

bool ge_transform_project(const GeTransformState& transform,
                         const float model[3],
                         float screen[3]) noexcept {
    const GeMatrix modelview = ge_matrix_multiply(transform.view, transform.world);

    float eye[3]{0.0f, 0.0f, 0.0f};
    ge_matrix_apply(modelview, model, eye);

    float clip[3]{0.0f, 0.0f, 0.0f};
    ge_matrix_apply(transform.projection, eye, clip);

    // The GE clips against the camera's -z axis, so the perspective divisor is
    // the distance in front of the eye.
    const float w = -eye[2];
    if (!(w > 1e-6f)) return false;

    screen[0] = (clip[0] / w * transform.viewport_scale[0] + transform.viewport_center[0]) / 16.0f +
                static_cast<float>(transform.offset_x) / 16.0f;
    screen[1] = (clip[1] / w * transform.viewport_scale[1] + transform.viewport_center[1]) / 16.0f +
                static_cast<float>(transform.offset_y) / 16.0f;
    screen[2] = clip[2] / w * 0.5f + 0.5f;
    return true;
}

} // namespace vr::psp
