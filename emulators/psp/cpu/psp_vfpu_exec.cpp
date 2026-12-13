#include "psp_vfpu_exec.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace vr::psp {
namespace {

constexpr float kPiOver2 = 1.57079632679489661923f;

[[nodiscard]] float vfpu_sin(float value) { return std::sin(value * kPiOver2); }
[[nodiscard]] float vfpu_cos(float value) { return std::cos(value * kPiOver2); }
[[nodiscard]] float vfpu_asin(float value) { return std::asin(value) / kPiOver2; }

// The Allegrex constant table used by vcst and the constant lanes of a prefix.
constexpr float kConstants[20] = {
    0.0f, 1.0f, 2.0f, 0.5f, 3.0f, 1.0f / 3.0f, 0.25f, 1.0f / 6.0f,
    1.41421356f, 0.70710678f, 1.41421356f, 0.70710678f,
    0.0f, 1.0f, 2.0f, 0.5f, 3.0f, 1.0f / 3.0f, 0.25f, 1.0f / 6.0f,
};

[[nodiscard]] float matrix_element(const Vfpu& vfpu, const VectorOperand& operand, int column, int row) {
    const int index = column * 32 + operand.base.matrix * 4 + row;
    return vfpu.s(index % Vfpu::kRegisterCount);
}

} // namespace

VfpuExecutor::VfpuExecutor(Vfpu& vfpu) : vfpu_(vfpu) {}

void VfpuExecutor::reset() noexcept {
    source_prefix_ = VfpuSourcePrefix{};
    dest_prefix_ = VfpuDestPrefix{};
    source_prefix_active_ = false;
    dest_prefix_active_ = false;
    unimplemented_.clear();
}

void VfpuExecutor::clear_prefixes() noexcept {
    source_prefix_ = VfpuSourcePrefix{};
    dest_prefix_ = VfpuDestPrefix{};
    source_prefix_active_ = false;
    dest_prefix_active_ = false;
}

void VfpuExecutor::note_unimplemented(const VfpuInstruction& instruction, std::uint32_t program_counter) {
    char buffer[64];
    std::snprintf(buffer, sizeof(buffer), "%s@%08X", instruction.name, program_counter);
    if (std::find(unimplemented_.begin(), unimplemented_.end(), buffer) == unimplemented_.end()) {
        unimplemented_.push_back(buffer);
    }
}

float VfpuExecutor::table_constant(int index) const {
    if (index < 0 || index >= 20) return 0.0f;
    return kConstants[index];
}

float VfpuExecutor::read_raw_lane(const VectorOperand& operand, std::uint8_t lane) const {
    return vfpu_.s(vfpu_lane_index(operand, lane));
}

float VfpuExecutor::read_lane(const VectorOperand& operand, std::uint8_t lane) const {
    if (source_prefix_active_) {
        if (source_prefix_.constant[lane]) {
            float value = table_constant(source_prefix_.swizzle[lane]);
            if (source_prefix_.absolute[lane]) value = std::fabs(value);
            if (source_prefix_.negate[lane]) value = -value;
            return value;
        }
        VectorOperand swizzled = operand;
        swizzled.base.row = static_cast<std::uint8_t>((operand.base.row + source_prefix_.swizzle[lane]) % 4);
        float value = read_raw_lane(swizzled, lane);
        if (source_prefix_.absolute[lane]) value = std::fabs(value);
        if (source_prefix_.negate[lane]) value = -value;
        return value;
    }
    return read_raw_lane(operand, lane);
}

bool VfpuExecutor::lane_masked(std::uint8_t lane) const {
    return dest_prefix_active_ && !dest_prefix_.write_mask[lane & 3u];
}

float VfpuExecutor::apply_saturation(std::uint8_t lane, float value) const {
    if (!dest_prefix_active_) return value;
    const std::uint8_t mode = dest_prefix_.saturation[lane & 3u];
    switch (mode) {
    case 1: return std::clamp(value, 0.0f, 1.0f);
    case 3: return std::clamp(value, -1.0f, 1.0f);
    default: return value;
    }
}

void VfpuExecutor::write_lane(const VectorOperand& operand, std::uint8_t lane, float value) {
    if (lane_masked(lane)) return;
    vfpu_.set_s(vfpu_lane_index(operand, lane), apply_saturation(lane, value));
}

bool VfpuExecutor::execute(const VfpuInstruction& instruction, std::uint32_t program_counter,
                            std::uint32_t gpr_base_value, PspMemory* memory) {
    const std::uint8_t size = instruction.vd.size;
    const std::uint32_t base_address = gpr_base_value + static_cast<std::uint32_t>(static_cast<std::int32_t>(instruction.offset));
    switch (instruction.opcode) {
    case VfpuOpcode::Vpfxs:
    case VfpuOpcode::Vpfxt: {
        source_prefix_ = decode_source_prefix(static_cast<std::uint32_t>(instruction.immediate));
        source_prefix_active_ = true;
        return true;
    }
    case VfpuOpcode::Vpfxd: {
        dest_prefix_ = decode_dest_prefix(static_cast<std::uint32_t>(instruction.immediate));
        dest_prefix_active_ = true;
        return true;
    }
    case VfpuOpcode::Vflush:
    case VfpuOpcode::Vsync:
    case VfpuOpcode::Vnop:
        return true;
    case VfpuOpcode::Viim: {
        const float value = static_cast<float>(instruction.immediate);
        for (std::uint8_t lane = 0; lane < size; ++lane) write_lane(instruction.vd, lane, value);
        clear_prefixes();
        return true;
    }
    case VfpuOpcode::Vfim: {
        const float value = static_cast<float>(instruction.immediate) / 4096.0f;
        for (std::uint8_t lane = 0; lane < size; ++lane) write_lane(instruction.vd, lane, value);
        clear_prefixes();
        return true;
    }
    case VfpuOpcode::VAdd:
    case VfpuOpcode::VSub:
    case VfpuOpcode::VMul:
    case VfpuOpcode::VDiv:
    case VfpuOpcode::VMin:
    case VfpuOpcode::VMax: {
        for (std::uint8_t lane = 0; lane < size; ++lane) {
            const float lhs = read_lane(instruction.vs, lane);
            const float rhs = read_lane(instruction.vt, lane);
            float result = lhs;
            switch (instruction.opcode) {
            case VfpuOpcode::VAdd: result = lhs + rhs; break;
            case VfpuOpcode::VSub: result = lhs - rhs; break;
            case VfpuOpcode::VMul: result = lhs * rhs; break;
            case VfpuOpcode::VDiv: result = rhs == 0.0f ? (lhs >= 0.0f ? INFINITY : -INFINITY) : lhs / rhs; break;
            case VfpuOpcode::VMin: result = lhs < rhs ? lhs : rhs; break;
            case VfpuOpcode::VMax: result = lhs > rhs ? lhs : rhs; break;
            default: break;
            }
            write_lane(instruction.vd, lane, result);
        }
        clear_prefixes();
        return true;
    }
    case VfpuOpcode::VDot:
    case VfpuOpcode::VHdp: {
        float sum = instruction.opcode == VfpuOpcode::VHdp ? 0.0f : 0.0f;
        for (std::uint8_t lane = 0; lane < size; ++lane) {
            sum += read_lane(instruction.vs, lane) * read_lane(instruction.vt, lane);
        }
        vfpu_.set_s(vfpu_lane_index(instruction.vd, 0), sum);
        clear_prefixes();
        return true;
    }
    case VfpuOpcode::VScl: {
        const float factor = read_raw_lane(instruction.vt, 0);
        for (std::uint8_t lane = 0; lane < size; ++lane) write_lane(instruction.vd, lane, read_lane(instruction.vs, lane) * factor);
        clear_prefixes();
        return true;
    }
    case VfpuOpcode::VCrs: {
        const float ax = read_lane(instruction.vs, 0);
        const float ay = read_lane(instruction.vs, 1);
        const float az = read_lane(instruction.vs, 2);
        const float bx = read_lane(instruction.vt, 0);
        const float by = read_lane(instruction.vt, 1);
        const float bz = read_lane(instruction.vt, 2);
        write_lane(instruction.vd, 0, ay * bz - az * by);
        write_lane(instruction.vd, 1, az * bx - ax * bz);
        write_lane(instruction.vd, 2, ax * by - ay * bx);
        clear_prefixes();
        return true;
    }
    case VfpuOpcode::VDet: {
        const int matrix = instruction.vs.base.matrix;
        const float a = matrix_element(vfpu_, instruction.vs, 0, 0);
        const float b = matrix_element(vfpu_, instruction.vs, 1, 0);
        const float c = matrix_element(vfpu_, instruction.vs, 2, 0);
        const float d = matrix_element(vfpu_, instruction.vs, 0, 1);
        const float e = matrix_element(vfpu_, instruction.vs, 1, 1);
        const float f = matrix_element(vfpu_, instruction.vs, 2, 1);
        const float g = matrix_element(vfpu_, instruction.vs, 0, 2);
        const float h = matrix_element(vfpu_, instruction.vs, 1, 2);
        const float i = matrix_element(vfpu_, instruction.vs, 2, 2);
        const float det = a * (e * i - f * h) - b * (d * i - f * g) + c * (d * h - e * g);
        vfpu_.set_s(vfpu_lane_index(VectorOperand{{0, static_cast<std::uint8_t>(matrix), 0}, 1, false}, 0), det);
        clear_prefixes();
        return true;
    }
    case VfpuOpcode::VCmp: {
        float accumulator = 1.0f;
        for (std::uint8_t lane = 0; lane < size; ++lane) {
            const float lhs = read_lane(instruction.vs, lane);
            const float rhs = read_lane(instruction.vt, lane);
            accumulator *= (lhs < rhs) ? 0.0f : (lhs > rhs ? 2.0f : 1.0f);
        }
        vfpu_.set_condition(accumulator >= 1.0f);
        vfpu_.set_control(3, static_cast<std::uint32_t>(accumulator));
        clear_prefixes();
        return true;
    }
    case VfpuOpcode::VScmp: {
        for (std::uint8_t lane = 0; lane < size; ++lane) {
            write_lane(instruction.vd, lane, read_lane(instruction.vs, lane) < read_lane(instruction.vt, lane) ? -1.0f : 1.0f);
        }
        clear_prefixes();
        return true;
    }
    case VfpuOpcode::VSge:
    case VfpuOpcode::VSlt: {
        for (std::uint8_t lane = 0; lane < size; ++lane) {
            const float lhs = read_lane(instruction.vs, lane);
            const float rhs = read_lane(instruction.vt, lane);
            const bool value = instruction.opcode == VfpuOpcode::VSge ? (lhs >= rhs) : (lhs < rhs);
            write_lane(instruction.vd, lane, value ? 1.0f : 0.0f);
        }
        clear_prefixes();
        return true;
    }
    case VfpuOpcode::VMov:
    case VfpuOpcode::VAbs:
    case VfpuOpcode::VNeg:
    case VfpuOpcode::VIdt:
    case VfpuOpcode::VZero:
    case VfpuOpcode::VOne:
    case VfpuOpcode::VSat0:
    case VfpuOpcode::VSat1:
    case VfpuOpcode::VRcp:
    case VfpuOpcode::VRsq:
    case VfpuOpcode::VSqrt:
    case VfpuOpcode::VSin:
    case VfpuOpcode::VCos:
    case VfpuOpcode::VExp2:
    case VfpuOpcode::VLog2:
    case VfpuOpcode::VAsin:
    case VfpuOpcode::VnRcp:
    case VfpuOpcode::VnSin:
    case VfpuOpcode::VRexp2: {
        for (std::uint8_t lane = 0; lane < size; ++lane) {
            const float source = instruction.dest_is_constant ? table_constant(instruction.constant_index)
                                                          : read_lane(instruction.vt, lane);
            float result = source;
            switch (instruction.opcode) {
            case VfpuOpcode::VMov: result = source; break;
            case VfpuOpcode::VAbs: result = std::fabs(source); break;
            case VfpuOpcode::VNeg: result = -source; break;
            case VfpuOpcode::VIdt: result = 1.0f; break;
            case VfpuOpcode::VZero: result = 0.0f; break;
            case VfpuOpcode::VOne: result = 1.0f; break;
            case VfpuOpcode::VSat0: result = std::clamp(source, 0.0f, 1.0f); break;
            case VfpuOpcode::VSat1: result = std::clamp(source, -1.0f, 1.0f); break;
            case VfpuOpcode::VRcp: result = 1.0f / source; break;
            case VfpuOpcode::VnRcp: result = source <= 0.0f ? INFINITY : 1.0f / source; break;
            case VfpuOpcode::VRsq: result = 1.0f / std::sqrt(source); break;
            case VfpuOpcode::VSqrt: result = std::sqrt(source); break;
            case VfpuOpcode::VSin: result = vfpu_sin(source); break;
            case VfpuOpcode::VnSin: result = vfpu_sin(source * 0.25f); break;
            case VfpuOpcode::VCos: result = vfpu_cos(source); break;
            case VfpuOpcode::VExp2: result = std::exp2(source); break;
            case VfpuOpcode::VRexp2: result = std::exp2(1.0f / source); break;
            case VfpuOpcode::VLog2: result = std::log2(source); break;
            case VfpuOpcode::VAsin: result = vfpu_asin(source); break;
            default: break;
            }
            write_lane(instruction.vd, lane, result);
        }
        clear_prefixes();
        return true;
    }
    case VfpuOpcode::Vcst: {
        const float value = table_constant(instruction.constant_index);
        for (std::uint8_t lane = 0; lane < size; ++lane) write_lane(instruction.vd, lane, value);
        clear_prefixes();
        return true;
    }
    case VfpuOpcode::Vf2iz:
    case VfpuOpcode::Vf2in: {
        for (std::uint8_t lane = 0; lane < size; ++lane) {
            const float source = read_lane(instruction.vs, lane);
            const float rounded = instruction.opcode == VfpuOpcode::Vf2in ? std::round(source) : std::trunc(source);
            vfpu_.set_s(vfpu_lane_index(instruction.vd, lane), static_cast<float>(rounded));
        }
        clear_prefixes();
        return true;
    }
    case VfpuOpcode::Vi2f: {
        for (std::uint8_t lane = 0; lane < size; ++lane) {
            const std::uint32_t raw = vfpu_.bits(vfpu_lane_index(instruction.vs, lane));
            write_lane(instruction.vd, lane, static_cast<float>(static_cast<std::int32_t>(raw)));
        }
        clear_prefixes();
        return true;
    }
    case VfpuOpcode::Vcmov: {
        for (std::uint8_t lane = 0; lane < size; ++lane) {
            if (vfpu_.condition()) write_lane(instruction.vd, lane, read_lane(instruction.vs, lane));
        }
        clear_prefixes();
        return true;
    }
    case VfpuOpcode::Vmmul: {
        const int n = static_cast<int>(instruction.matrix_size);
        for (int column = 0; column < n; ++column) {
            for (int row = 0; row < n; ++row) {
                float sum = 0.0f;
                for (int k = 0; k < n; ++k) {
                    sum += matrix_element(vfpu_, instruction.vs, k, row) *
                           matrix_element(vfpu_, instruction.vt, column, k);
                }
                vfpu_.set_s(column * 32 + instruction.vd.base.matrix * 4 + row, sum);
            }
        }
        clear_prefixes();
        return true;
    }
    case VfpuOpcode::Vtfm2:
    case VfpuOpcode::Vtfm3:
    case VfpuOpcode::Vtfm4:
    case VfpuOpcode::Vhtfm2:
    case VfpuOpcode::Vhtfm3:
    case VfpuOpcode::Vhtfm4: {
        const int n = static_cast<int>(instruction.matrix_size);
        const int lanes = static_cast<int>(instruction.vd.size);
        for (int row = 0; row < lanes; ++row) {
            float sum = 0.0f;
            for (int k = 0; k < n; ++k) sum += matrix_element(vfpu_, instruction.vs, k, row) * read_lane(instruction.vt, static_cast<std::uint8_t>(k));
            write_lane(instruction.vd, static_cast<std::uint8_t>(row), sum);
        }
        clear_prefixes();
        return true;
    }
    case VfpuOpcode::Vmscl: {
        const int n = static_cast<int>(instruction.matrix_size);
        const float factor = read_raw_lane(instruction.vt, 0);
        for (int column = 0; column < n; ++column) {
            for (int row = 0; row < n; ++row) {
                vfpu_.set_s(column * 32 + instruction.vd.base.matrix * 4 + row,
                            matrix_element(vfpu_, instruction.vs, column, row) * factor);
            }
        }
        clear_prefixes();
        return true;
    }
    case VfpuOpcode::Vmmov: {
        const int n = static_cast<int>(instruction.matrix_size);
        for (int column = 0; column < n; ++column) {
            for (int row = 0; row < n; ++row) {
                vfpu_.set_s(column * 32 + instruction.vd.base.matrix * 4 + row,
                            matrix_element(vfpu_, instruction.vs, column, row));
            }
        }
        clear_prefixes();
        return true;
    }
    case VfpuOpcode::VMidt:
    case VfpuOpcode::VMzero:
    case VfpuOpcode::VMone: {
        const int n = static_cast<int>(instruction.matrix_size);
        for (int column = 0; column < n; ++column) {
            for (int row = 0; row < n; ++row) {
                float value = 0.0f;
                if (instruction.opcode == VfpuOpcode::VMidt) value = (column == row) ? 1.0f : 0.0f;
                if (instruction.opcode == VfpuOpcode::VMone) value = 1.0f;
                vfpu_.set_s(column * 32 + instruction.vd.base.matrix * 4 + row, value);
            }
        }
        clear_prefixes();
        return true;
    }
    case VfpuOpcode::LvS: {
        if (memory == nullptr) return false;
        for (std::uint8_t lane = 0; lane < size; ++lane) {
            const std::uint32_t address = base_address + static_cast<std::uint32_t>(lane) * 4u;
            std::uint32_t raw = 0;
            if (!memory->read_u32(address, raw)) return false;
            vfpu_.set_bits(vfpu_lane_index(instruction.vt, lane), raw);
        }
        clear_prefixes();
        return true;
    }
    case VfpuOpcode::LvQ: {
        if (memory == nullptr) return false;
        for (std::uint8_t lane = 0; lane < 4; ++lane) {
            std::uint32_t raw = 0;
            if (!memory->read_u32(base_address + lane * 4u, raw)) return false;
            vfpu_.set_bits(vfpu_lane_index(instruction.vt, lane), raw);
        }
        clear_prefixes();
        return true;
    }
    case VfpuOpcode::SvS: {
        if (memory == nullptr) return false;
        for (std::uint8_t lane = 0; lane < size; ++lane) {
            if (!memory->write_u32(base_address + lane * 4u, vfpu_.bits(vfpu_lane_index(instruction.vt, lane)))) return false;
        }
        clear_prefixes();
        return true;
    }
    case VfpuOpcode::SvQ: {
        if (memory == nullptr) return false;
        for (std::uint8_t lane = 0; lane < 4; ++lane) {
            if (!memory->write_u32(base_address + lane * 4u, vfpu_.bits(vfpu_lane_index(instruction.vt, lane)))) return false;
        }
        clear_prefixes();
        return true;
    }
    default:
        note_unimplemented(instruction, program_counter);
        return false;
    }
}

} // namespace vr::psp
