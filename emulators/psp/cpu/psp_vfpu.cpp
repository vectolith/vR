#include "psp_vfpu.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>

namespace vr::psp {
namespace {

[[nodiscard]] int clamp_index(int index) noexcept {
    if (index < 0) return 0;
    if (index >= Vfpu::kRegisterCount) return Vfpu::kRegisterCount - 1;
    return index;
}

[[nodiscard]] std::uint32_t float_bits(float value) noexcept {
    std::uint32_t bits = 0;
    std::memcpy(&bits, &value, sizeof(bits));
    return bits;
}

[[nodiscard]] float bits_float(std::uint32_t bits) noexcept {
    float value = 0.0f;
    std::memcpy(&value, &bits, sizeof(value));
    return value;
}

} // namespace

void Vfpu::reset() noexcept {
    registers_.fill(0.0f);
    control_.fill(0);
    condition_ = false;
}

float Vfpu::s(int index) const noexcept {
    return registers_[static_cast<std::size_t>(clamp_index(index))];
}

void Vfpu::set_s(int index, float value) noexcept {
    registers_[static_cast<std::size_t>(clamp_index(index))] = value;
}

std::uint32_t Vfpu::bits(int index) const noexcept {
    return float_bits(s(index));
}

void Vfpu::set_bits(int index, std::uint32_t value) noexcept {
    set_s(index, bits_float(value));
}

std::array<float, 4> Vfpu::row(int matrix, int row_index) const noexcept {
    const int base = clamp_index(matrix * 16 + row_index * 4);
    return {s(base), s(base + 1), s(base + 2), s(base + 3)};
}

void Vfpu::set_row(int matrix, int row_index, const std::array<float, 4>& values) noexcept {
    const int base = clamp_index(matrix * 16 + row_index * 4);
    for (int i = 0; i < 4; ++i) set_s(base + i, values[static_cast<std::size_t>(i)]);
}

float Vfpu::element(int matrix, int column, int row_index) const noexcept {
    // Matrices are stored row-major: S[matrix * 16 + row * 4 + column].
    return s(matrix * 16 + row_index * 4 + column);
}

void Vfpu::add(int dest, int lhs, int rhs) noexcept {
    for (int i = 0; i < 4; ++i) set_s(dest + i, s(lhs + i) + s(rhs + i));
}

void Vfpu::sub(int dest, int lhs, int rhs) noexcept {
    for (int i = 0; i < 4; ++i) set_s(dest + i, s(lhs + i) - s(rhs + i));
}

void Vfpu::mul(int dest, int lhs, int rhs) noexcept {
    for (int i = 0; i < 4; ++i) set_s(dest + i, s(lhs + i) * s(rhs + i));
}

void Vfpu::div(int dest, int lhs, int rhs) noexcept {
    for (int i = 0; i < 4; ++i) {
        const float divisor = s(rhs + i);
        set_s(dest + i, divisor == 0.0f ? std::copysign(std::numeric_limits<float>::infinity(), s(lhs + i)) : s(lhs + i) / divisor);
    }
}

void Vfpu::min(int dest, int lhs, int rhs) noexcept {
    for (int i = 0; i < 4; ++i) set_s(dest + i, std::min(s(lhs + i), s(rhs + i)));
}

void Vfpu::max(int dest, int lhs, int rhs) noexcept {
    for (int i = 0; i < 4; ++i) set_s(dest + i, std::max(s(lhs + i), s(rhs + i)));
}

void Vfpu::neg(int dest, int source) noexcept {
    for (int i = 0; i < 4; ++i) set_s(dest + i, -s(source + i));
}

void Vfpu::abs(int dest, int source) noexcept {
    for (int i = 0; i < 4; ++i) set_s(dest + i, std::fabs(s(source + i)));
}

void Vfpu::sqrt(int dest, int source) noexcept {
    for (int i = 0; i < 4; ++i) set_s(dest + i, std::sqrt(s(source + i)));
}

void Vfpu::rcp(int dest, int source) noexcept {
    for (int i = 0; i < 4; ++i) {
        const float value = s(source + i);
        set_s(dest + i, value == 0.0f ? std::numeric_limits<float>::infinity() : 1.0f / value);
    }
}

void Vfpu::rsq(int dest, int source) noexcept {
    for (int i = 0; i < 4; ++i) set_s(dest + i, 1.0f / std::sqrt(s(source + i)));
}

void Vfpu::scale(int dest, int source, float factor) noexcept {
    for (int i = 0; i < 4; ++i) set_s(dest + i, s(source + i) * factor);
}

void Vfpu::move(int dest, int source) noexcept {
    for (int i = 0; i < 4; ++i) set_s(dest + i, s(source + i));
}

void Vfpu::zero(int dest) noexcept {
    for (int i = 0; i < 4; ++i) set_s(dest + i, 0.0f);
}

void Vfpu::one(int dest) noexcept {
    for (int i = 0; i < 4; ++i) set_s(dest + i, 1.0f);
}

float Vfpu::dot(int lhs, int rhs) const noexcept {
    float total = 0.0f;
    for (int i = 0; i < 3; ++i) total += s(lhs + i) * s(rhs + i);
    return total;
}

float Vfpu::homogeneous_dot(int lhs, int rhs) const noexcept {
    float total = 0.0f;
    for (int i = 0; i < 4; ++i) total += s(lhs + i) * s(rhs + i);
    return total;
}

void Vfpu::matrix_multiply(int dest_matrix, int lhs_matrix, int rhs_matrix) noexcept {
    std::array<float, 16> result{};
    for (int r = 0; r < 4; ++r) {
        for (int c = 0; c < 4; ++c) {
            float total = 0.0f;
            for (int k = 0; k < 4; ++k) {
                total += element(lhs_matrix, k, r) * element(rhs_matrix, c, k);
            }
            result[static_cast<std::size_t>(r * 4 + c)] = total;
        }
    }
    for (int i = 0; i < 16; ++i) set_s(dest_matrix * 16 + i, result[static_cast<std::size_t>(i)]);
}

void Vfpu::matrix_identity(int dest_matrix) noexcept {
    for (int r = 0; r < 4; ++r) {
        for (int c = 0; c < 4; ++c) set_s(dest_matrix * 16 + r * 4 + c, r == c ? 1.0f : 0.0f);
    }
}

void Vfpu::matrix_zero(int dest_matrix) noexcept {
    for (int i = 0; i < 16; ++i) set_s(dest_matrix * 16 + i, 0.0f);
}

void Vfpu::integer_to_float(int dest, int source) noexcept {
    for (int i = 0; i < 4; ++i) set_s(dest + i, static_cast<float>(static_cast<std::int32_t>(bits(source + i))));
}

void Vfpu::float_to_integer(int dest, int source) noexcept {
    for (int i = 0; i < 4; ++i) set_bits(dest + i, static_cast<std::uint32_t>(static_cast<std::int32_t>(std::nearbyint(s(source + i)))));
}

void Vfpu::float_to_integer_truncate(int dest, int source) noexcept {
    for (int i = 0; i < 4; ++i) set_bits(dest + i, static_cast<std::uint32_t>(static_cast<std::int32_t>(std::trunc(s(source + i)))));
}

void Vfpu::constant(int dest, int index) noexcept {
    static constexpr float kConstants[8] = {
        0.0f,
        1.0f,
        2.0f,
        0.5f,
        3.0f,
        3.14159265358979323846f,
        2.71828182845904523536f,
        1.41421356237309504880f
    };
    const float value = kConstants[static_cast<std::size_t>(std::clamp(index, 0, 7))];
    for (int i = 0; i < 4; ++i) set_s(dest + i, value);
}

void Vfpu::compare(int lhs, int rhs) noexcept {
    bool equal = true;
    for (int i = 0; i < 4; ++i) {
        if (s(lhs + i) != s(rhs + i)) { equal = false; break; }
    }
    condition_ = equal;
}

void Vfpu::move_if_condition(int dest, int source, bool when_true) noexcept {
    if (condition_ == when_true) move(dest, source);
}

std::uint32_t Vfpu::control(int index) const noexcept {
    if (index < 0 || index >= kControlCount) return 0;
    return control_[static_cast<std::size_t>(index)];
}

void Vfpu::set_control(int index, std::uint32_t value) noexcept {
    if (index < 0 || index >= kControlCount) return;
    control_[static_cast<std::size_t>(index)] = value;
}

} // namespace vr::psp
