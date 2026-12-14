#pragma once

#include <array>
#include <cstdint>

namespace vr::psp {

// Allegrex VFPU register file and arithmetic core.
//
// The hardware exposes 128 32-bit float registers addressed S0..S127. Software
// also views them as eight 4x4 matrices (M000..M733) for the matrix ops, and as
// 32-bit integers through the MTV/MFV transfers. This class owns that state and
// the arithmetic; instruction decode lives with the CPU.
    class Vfpu {
    public:
        static constexpr int kRegisterCount = 128;
        static constexpr int kMatrixCount = 8;
        static constexpr int kControlCount = 16;

    void reset() noexcept;

    [[nodiscard]] float s(int index) const noexcept;
    void set_s(int index, float value) noexcept;
    [[nodiscard]] std::uint32_t bits(int index) const noexcept;
    void set_bits(int index, std::uint32_t value) noexcept;

    // Reads matrix m row r (four consecutive S registers).
    [[nodiscard]] std::array<float, 4> row(int matrix, int row_index) const noexcept;
    void set_row(int matrix, int row_index, const std::array<float, 4>& values) noexcept;

    // Element of a matrix, m in 0..7, column and row in 0..3.
    [[nodiscard]] float element(int matrix, int column, int row_index) const noexcept;

    // Vector arithmetic over four consecutive registers.
    void add(int dest, int lhs, int rhs) noexcept;
    void sub(int dest, int lhs, int rhs) noexcept;
    void mul(int dest, int lhs, int rhs) noexcept;
    void div(int dest, int lhs, int rhs) noexcept;
    void min(int dest, int lhs, int rhs) noexcept;
    void max(int dest, int lhs, int rhs) noexcept;
    void neg(int dest, int source) noexcept;
    void abs(int dest, int source) noexcept;
    void sqrt(int dest, int source) noexcept;
    void rcp(int dest, int source) noexcept;
    void rsq(int dest, int source) noexcept;
    void scale(int dest, int source, float factor) noexcept;
    void move(int dest, int source) noexcept;
    void zero(int dest) noexcept;
    void one(int dest) noexcept;

    [[nodiscard]] float dot(int lhs, int rhs) const noexcept;
    [[nodiscard]] float homogeneous_dot(int lhs, int rhs) const noexcept;

    // dest = lhs * rhs for 4x4 matrices.
    void matrix_multiply(int dest_matrix, int lhs_matrix, int rhs_matrix) noexcept;
    void matrix_identity(int dest_matrix) noexcept;
    void matrix_zero(int dest_matrix) noexcept;

    // Conversions between float and 32-bit integer registers.
    void integer_to_float(int dest, int source) noexcept;
    void float_to_integer(int dest, int source) noexcept;
    void float_to_integer_truncate(int dest, int source) noexcept;

    // Constants: index selects from the Allegrex constant table (0 = 0.0,
    // 1 = 1.0, 2 = 2.0, 3 = 0.5, 4 = 3.0, 5 = pi, 6 = e, 7 = sqrt(2)).
    void constant(int dest, int index) noexcept;

    // Conditional moves driven by the VFPU condition register.
    void compare(int lhs, int rhs) noexcept;
    [[nodiscard]] bool condition() const noexcept { return condition_; }
    void set_condition(bool value) noexcept { condition_ = value; }
    void move_if_condition(int dest, int source, bool when_true) noexcept;

    [[nodiscard]] std::uint32_t control(int index) const noexcept;
    void set_control(int index, std::uint32_t value) noexcept;

        // Whole-file access, used to save and restore the registers across a
        // thread switch. The VFPU is per-thread state on the Allegrex.
        [[nodiscard]] const std::array<float, kRegisterCount>& registers() const noexcept { return registers_; }
        void set_registers(const std::array<float, kRegisterCount>& registers) noexcept { registers_ = registers; }
        [[nodiscard]] const std::array<std::uint32_t, kControlCount>& control_array() const noexcept { return control_; }
        void set_control_array(const std::array<std::uint32_t, kControlCount>& control) noexcept { control_ = control; }

    private:
        std::array<float, kRegisterCount> registers_{};
    std::array<std::uint32_t, kControlCount> control_{};
    bool condition_{false};
};

} // namespace vr::psp
