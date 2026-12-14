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

[[nodiscard]] std::uint32_t float_bits(float value) {
    std::uint32_t bits = 0;
    std::memcpy(&bits, &value, sizeof(bits));
    return bits;
}

// Single-to-half conversion with round to nearest even, and the exact inverse.
[[nodiscard]] std::uint16_t float_to_half_bits(float value) {
    const std::uint32_t bits = float_bits(value);
    const std::uint32_t sign = (bits >> 16) & 0x8000u;
    const std::uint32_t raw_exponent = (bits >> 23) & 0xFFu;
    std::uint32_t mantissa = bits & 0x007FFFFFu;
    if (raw_exponent == 0xFFu) {
        const std::uint32_t payload = mantissa != 0u ? (0x200u | (mantissa >> 13)) : 0u;
        return static_cast<std::uint16_t>(sign | 0x7C00u | payload);
    }
    const int exponent = static_cast<int>(raw_exponent) - 127 + 15;
    if (exponent >= 0x1F) return static_cast<std::uint16_t>(sign | 0x7C00u);
    if (exponent <= 0) {
        if (exponent < -10) return static_cast<std::uint16_t>(sign);
        mantissa |= 0x00800000u;
        const std::uint32_t shift = static_cast<std::uint32_t>(1 - exponent + 13);
        std::uint32_t half = mantissa >> shift;
        const std::uint32_t remainder = mantissa & ((1u << shift) - 1u);
        const std::uint32_t halfway = 1u << (shift - 1u);
        if (remainder > halfway || (remainder == halfway && (half & 1u) != 0u)) ++half;
        return static_cast<std::uint16_t>(sign | half);
    }
    std::uint32_t half = (static_cast<std::uint32_t>(exponent) << 10) | (mantissa >> 13);
    const std::uint32_t remainder = mantissa & 0x1FFFu;
    if (remainder > 0x1000u || (remainder == 0x1000u && (half & 1u) != 0u)) ++half;
    return static_cast<std::uint16_t>(sign | half);
}

[[nodiscard]] float half_bits_to_float(std::uint16_t half) {
    const std::uint32_t sign = static_cast<std::uint32_t>(half & 0x8000u) << 16;
    const std::uint32_t exponent = (half >> 10) & 0x1Fu;
    const std::uint32_t mantissa = half & 0x3FFu;
    std::uint32_t bits = sign;
    if (exponent == 0u) {
        if (mantissa != 0u) {
            std::uint32_t normalised = mantissa;
            int shift = -1;
            do {
                ++shift;
                normalised <<= 1;
            } while ((normalised & 0x400u) == 0u);
            bits = sign | (static_cast<std::uint32_t>(127 - 15 - shift) << 23) | ((normalised & 0x3FFu) << 13);
        }
    } else if (exponent == 0x1Fu) {
        bits = sign | 0x7F800000u | (mantissa << 13);
    } else {
        bits = sign | ((exponent - 15u + 127u) << 23) | (mantissa << 13);
    }
    float out = 0.0f;
    std::memcpy(&out, &bits, sizeof(out));
    return out;
}

// Lane index for an instruction whose result is wider than the declared vector
// size (the unpack forms write several lanes per source element).
[[nodiscard]] int expand_index(const VectorOperand& operand, int lane, int total_lanes) {
    VectorOperand wide = operand;
    wide.size = static_cast<std::uint8_t>(total_lanes > 0 ? total_lanes : 1);
    return vfpu_lane_index(wide, lane);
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

void VfpuExecutor::restore_prefixes(const VfpuSourcePrefix& source, const VfpuDestPrefix& dest,
                                    bool source_active, bool dest_active) noexcept {
    source_prefix_ = source;
    dest_prefix_ = dest;
    source_prefix_active_ = source_active;
    dest_prefix_active_ = dest_active;
}

void VfpuExecutor::note_unimplemented(const VfpuInstruction& instruction, std::uint32_t program_counter) {
    char buffer[64];
    std::snprintf(buffer, sizeof(buffer), "%s@%08X", instruction.name, program_counter);
    if (std::find(unimplemented_.begin(), unimplemented_.end(), buffer) == unimplemented_.end()) {
        unimplemented_.push_back(buffer);
    }
}

std::uint32_t VfpuExecutor::next_random() noexcept {
    std::uint32_t value = rng_state_;
    value ^= value << 13;
    value ^= value >> 17;
    value ^= value << 5;
    rng_state_ = value == 0u ? 0x2545F491u : value;
    return rng_state_;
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
                                                              : read_lane(instruction.vs, lane);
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
    case VfpuOpcode::Vf2in:
    case VfpuOpcode::Vf2iu:
    case VfpuOpcode::Vf2id: {
        for (std::uint8_t lane = 0; lane < size; ++lane) {
            const float source = read_lane(instruction.vs, lane);
            float rounded = std::trunc(source);
            if (instruction.opcode == VfpuOpcode::Vf2in) rounded = std::round(source);
            else if (instruction.opcode == VfpuOpcode::Vf2iu) rounded = std::ceil(source);
            else if (instruction.opcode == VfpuOpcode::Vf2id) rounded = std::floor(source);
            vfpu_.set_s(vfpu_lane_index(instruction.vd, lane), static_cast<float>(rounded));
        }
        clear_prefixes();
        return true;
    }
    case VfpuOpcode::Vt4444:
    case VfpuOpcode::Vt5551:
    case VfpuOpcode::Vt5650: {
        // Two ABGR8888 pixels per output word, low pixel first. The alpha channel
        // is dropped entirely by the 5650 form, which is what the hardware does.
        const auto convert = [this, &instruction](std::uint32_t pixel) -> std::uint32_t {
            const std::uint32_t a = (pixel >> 24) & 0xFFu;
            const std::uint32_t b = (pixel >> 16) & 0xFFu;
            const std::uint32_t g = (pixel >> 8) & 0xFFu;
            const std::uint32_t r = pixel & 0xFFu;
            switch (instruction.opcode) {
            case VfpuOpcode::Vt4444:
                return ((a >> 4) << 12) | ((b >> 4) << 8) | ((g >> 4) << 4) | (r >> 4);
            case VfpuOpcode::Vt5551:
                return ((a >> 7) << 15) | ((b >> 3) << 10) | ((g >> 3) << 5) | (r >> 3);
            default:
                return ((b >> 3) << 11) | ((g >> 2) << 5) | (r >> 3);
            }
        };
        for (int word = 0; word < 2; ++word) {
            const std::uint32_t low = vfpu_.bits(vfpu_lane_index(instruction.vs, word * 2));
            const std::uint32_t high = vfpu_.bits(vfpu_lane_index(instruction.vs, word * 2 + 1));
            vfpu_.set_bits(vfpu_lane_index(instruction.vd, word), convert(low) | (convert(high) << 16));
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
        // Bit 6 of the selector means "test each lane's own condition bit", which
        // the single condition register cannot express; the whole-register bit is
        // used instead and the two forms agree whenever the flag is uniform.
        const bool condition = instruction.when_false ? !vfpu_.condition() : vfpu_.condition();
        for (std::uint8_t lane = 0; lane < size; ++lane) {
            if (condition) write_lane(instruction.vd, lane, read_lane(instruction.vs, lane));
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
    case VfpuOpcode::VSbn: {
        // Replaces the exponent of the first lane with 127 + the integer read of
        // the rt lane; the other lanes pass through untouched.
        const std::uint32_t source = vfpu_.bits(vfpu_lane_index(instruction.vs, 0));
        const std::uint32_t exponent = (127u + float_bits(read_lane(instruction.vt, 0))) & 0xFFu;
        const std::uint32_t previous = source & 0x7F800000u;
        std::uint32_t result = source;
        if (previous != 0u && previous != 0x7F800000u) {
            result = (source & ~0x7F800000u) | (exponent << 23);
        }
        vfpu_.set_bits(vfpu_lane_index(instruction.vd, 0), result);
        for (std::uint8_t lane = 1; lane < size; ++lane) {
            vfpu_.set_bits(vfpu_lane_index(instruction.vd, lane), vfpu_.bits(vfpu_lane_index(instruction.vs, lane)));
        }
        clear_prefixes();
        return true;
    }
    case VfpuOpcode::VSbz: {
        // Zero the exponent so the value lands in [1, 2). Zero and NaN pass through.
        const std::uint32_t source = vfpu_.bits(vfpu_lane_index(instruction.vs, 0));
        const std::uint32_t exponent = source & 0x7F800000u;
        const std::uint32_t result = (exponent == 0u || exponent == 0x7F800000u)
                                         ? source
                                         : ((source & 0x007FFFFFu) | 0x3F800000u);
        vfpu_.set_bits(vfpu_lane_index(instruction.vd, 0), result);
        for (std::uint8_t lane = 1; lane < size; ++lane) {
            vfpu_.set_bits(vfpu_lane_index(instruction.vd, lane), vfpu_.bits(vfpu_lane_index(instruction.vs, lane)));
        }
        clear_prefixes();
        return true;
    }
    case VfpuOpcode::VLgb: {
        const float source = read_lane(instruction.vs, 0);
        float result = source;
        if (source == 0.0f) {
            result = -INFINITY;
        } else if (std::isinf(source)) {
            result = INFINITY;
        } else if (!std::isnan(source)) {
            int exponent = 0;
            std::frexp(std::fabs(source), &exponent);
            result = static_cast<float>(exponent - 1);
        }
        write_lane(instruction.vd, 0, result);
        for (std::uint8_t lane = 1; lane < size; ++lane) {
            vfpu_.set_bits(vfpu_lane_index(instruction.vd, lane), vfpu_.bits(vfpu_lane_index(instruction.vs, lane)));
        }
        clear_prefixes();
        return true;
    }
    case VfpuOpcode::Vwbn: {
        // Rescales the mantissa into a new exponent, in the same bit terms as vsbn.
        const std::uint32_t exponent = static_cast<std::uint32_t>(instruction.immediate) & 0xFFu;
        const std::uint32_t source = vfpu_.bits(vfpu_lane_index(instruction.vs, 0));
        const std::uint32_t sign = source & 0x80000000u;
        const std::uint32_t previous = (source & 0x7F800000u) >> 23;
        std::uint32_t mantissa = (source & 0x007FFFFFu) | 0x00800000u;
        std::uint32_t result = source;
        if (previous != 0xFFu && previous != 0u) {
            if (exponent > previous) {
                const int shift = static_cast<int>((exponent - previous) & 0xFu);
                mantissa >>= shift;
            } else {
                const int shift = static_cast<int>((previous - exponent) & 0xFu);
                mantissa <<= shift;
            }
            result = sign | (mantissa & 0x007FFFFFu) | (exponent << 23);
        } else {
            result = source | (exponent << 23);
        }
        vfpu_.set_bits(vfpu_lane_index(instruction.vd, 0), result);
        for (std::uint8_t lane = 1; lane < size; ++lane) {
            vfpu_.set_bits(vfpu_lane_index(instruction.vd, lane), vfpu_.bits(vfpu_lane_index(instruction.vs, lane)));
        }
        clear_prefixes();
        return true;
    }
        case VfpuOpcode::Vrot: {
            // One row of a rotation. Bits 20..16 of the immediate pick the sine and
            // cosine lanes and the sign of the sine.
            //
            // The hardware reads element 0 of vs through the S prefix for the sine,
            // but folds the trigger's own sign bit in afterwards, which keeps zero
            // exact; the cosine lane reads the untouched element and ignores every
            // prefix. The D prefix applies to every lane except the cosine one, whose
            // mask and saturation fields are cleared for this write.
            const std::uint32_t imm = static_cast<std::uint32_t>(instruction.immediate) & 0x1Fu;
            const int sine_lane = static_cast<int>((imm >> 2) & 3u);
            const int cosine_lane = static_cast<int>(imm & 3u);
            const bool negate_sine = (imm & 0x10u) != 0;
            const bool broadcast = sine_lane == cosine_lane;

            const float raw_angle = read_raw_lane(instruction.vs, 0);
            const bool saved_negate = source_prefix_active_ ? source_prefix_.negate[0] : false;
            if (source_prefix_active_) source_prefix_.negate[0] = false;
            const float sine_input = read_lane(instruction.vs, 0);
            if (source_prefix_active_) source_prefix_.negate[0] = saved_negate;

            float sine = vfpu_sin(sine_input);
            if (negate_sine) sine = -sine;

            float d[4] = {0.0f, 0.0f, 0.0f, 0.0f};
            if (broadcast) {
                d[0] = sine;
                d[1] = sine;
                d[2] = sine;
                d[3] = sine;
            } else {
                d[sine_lane & 3] = sine;
            }
            // When the destination shares the source register, the cosine is taken
            // from the value that was just written, not from the stale register.
            const int sine_slot = vfpu_lane_index(instruction.vd, static_cast<std::uint8_t>(sine_lane & 3));
            const int source_slot = vfpu_lane_index(instruction.vs, 0);
            const float cosine = sine_slot == source_slot ? vfpu_cos(d[sine_lane & 3]) : vfpu_cos(raw_angle);
            d[cosine_lane & 3] = cosine;

            for (std::uint8_t lane = 0; lane < size; ++lane) {
                if (static_cast<int>(lane) == (cosine_lane & 3)) {
                    // The D prefix never reaches the cosine lane.
                    vfpu_.set_s(vfpu_lane_index(instruction.vd, lane), d[lane & 3u]);
                    continue;
                }
                write_lane(instruction.vd, lane, d[lane & 3u]);
            }
            clear_prefixes();
            return true;
        }
    case VfpuOpcode::Vcrsp:
    case VfpuOpcode::Vqmul: {
        const bool quaternion = instruction.opcode == VfpuOpcode::Vqmul;
        const int lanes = quaternion ? 4 : 3;
        float a[4] = {0.0f, 0.0f, 0.0f, 0.0f};
        float b[4] = {0.0f, 0.0f, 0.0f, 0.0f};
        for (int lane = 0; lane < lanes; ++lane) {
            a[lane] = read_lane(instruction.vs, static_cast<std::uint8_t>(lane));
            b[lane] = read_lane(instruction.vt, static_cast<std::uint8_t>(lane));
        }
        float d[4] = {0.0f, 0.0f, 0.0f, 0.0f};
        if (quaternion) {
            // Hamilton product rs * rt in the Allegrex lane order.
            d[0] = a[3] * b[0] - a[2] * b[1] + a[1] * b[2] + a[0] * b[3];
            d[1] = a[3] * b[1] + a[2] * b[0] - a[0] * b[2] + a[1] * b[3];
            d[2] = a[3] * b[2] + a[2] * b[3] - a[1] * b[0] + a[0] * b[1];
            d[3] = a[3] * b[3] - a[2] * b[2] - a[1] * b[1] - a[0] * b[0];
        } else {
            d[0] = a[1] * b[2] - a[2] * b[1];
            d[1] = a[2] * b[0] - a[0] * b[2];
            d[2] = a[0] * b[1] - a[1] * b[0];
        }
        for (int lane = 0; lane < lanes; ++lane) write_lane(instruction.vd, static_cast<std::uint8_t>(lane), d[lane]);
        clear_prefixes();
        return true;
    }
    case VfpuOpcode::Vsrt1:
    case VfpuOpcode::Vsrt2:
    case VfpuOpcode::Vsrt3:
    case VfpuOpcode::Vsrt4: {
        const float s0 = read_lane(instruction.vs, 0);
        const float s1 = read_lane(instruction.vs, 1);
        const float s2 = read_lane(instruction.vs, 2);
        const float s3 = read_lane(instruction.vs, 3);
        float d0 = 0.0f;
        float d1 = 0.0f;
        float d2 = 0.0f;
        float d3 = 0.0f;
        if (instruction.opcode == VfpuOpcode::Vsrt1) {
            d0 = std::min(s0, s1); d1 = std::max(s0, s1);
            d2 = std::min(s2, s3); d3 = std::max(s2, s3);
        } else if (instruction.opcode == VfpuOpcode::Vsrt2) {
            d0 = std::min(s0, s3); d1 = std::min(s1, s2);
            d2 = std::max(s1, s2); d3 = std::max(s0, s3);
        } else if (instruction.opcode == VfpuOpcode::Vsrt3) {
            d0 = std::max(s0, s1); d1 = std::min(s0, s1);
            d2 = std::max(s2, s3); d3 = std::min(s2, s3);
        } else {
            d0 = std::max(s0, s3); d1 = std::max(s1, s2);
            d2 = std::min(s1, s2); d3 = std::min(s0, s3);
        }
        const float results[4] = {d0, d1, d2, d3};
        for (std::uint8_t lane = 0; lane < size; ++lane) write_lane(instruction.vd, lane, results[lane & 3u]);
        clear_prefixes();
        return true;
    }
    case VfpuOpcode::Vbfy1:
    case VfpuOpcode::Vbfy2: {
        const float s0 = read_lane(instruction.vs, 0);
        const float s1 = read_lane(instruction.vs, 1);
        const float s2 = read_lane(instruction.vs, 2);
        const float s3 = read_lane(instruction.vs, 3);
        float results[4] = {0.0f, 0.0f, 0.0f, 0.0f};
        if (instruction.opcode == VfpuOpcode::Vbfy1) {
            results[0] = s0 + s1;
            results[1] = s0 - s1;
            results[2] = s2 + s3;
            results[3] = s2 - s3;
        } else {
            results[0] = s0 + s2;
            results[1] = s1 + s3;
            results[2] = s0 - s2;
            results[3] = s1 - s3;
        }
        for (std::uint8_t lane = 0; lane < size; ++lane) write_lane(instruction.vd, lane, results[lane & 3u]);
        clear_prefixes();
        return true;
    }
    case VfpuOpcode::Vocp: {
        for (std::uint8_t lane = 0; lane < size; ++lane) write_lane(instruction.vd, lane, 1.0f - read_lane(instruction.vs, lane));
        clear_prefixes();
        return true;
    }
    case VfpuOpcode::Vsocp: {
        const int inputs = std::max(1, static_cast<int>(size));
        const int outputs = inputs * 2;
        for (int lane = 0; lane < inputs; ++lane) {
            const float value = read_lane(instruction.vs, static_cast<std::uint8_t>(lane));
            vfpu_.set_s(expand_index(instruction.vd, lane * 2, outputs), std::clamp(1.0f - value, 0.0f, 1.0f));
            vfpu_.set_s(expand_index(instruction.vd, lane * 2 + 1, outputs), std::clamp(value, 0.0f, 1.0f));
        }
        clear_prefixes();
        return true;
    }
    case VfpuOpcode::Vsgn: {
        for (std::uint8_t lane = 0; lane < size; ++lane) {
            const float value = read_lane(instruction.vs, lane);
            write_lane(instruction.vd, lane, value < 0.0f ? -1.0f : (value > 0.0f ? 1.0f : 0.0f));
        }
        clear_prefixes();
        return true;
    }
    case VfpuOpcode::Vfad:
    case VfpuOpcode::Vavg: {
        float sum = 0.0f;
        for (std::uint8_t lane = 0; lane < size; ++lane) sum += read_lane(instruction.vs, lane);
        if (instruction.opcode == VfpuOpcode::Vavg) sum /= static_cast<float>(std::max(1, static_cast<int>(size)));
        write_lane(instruction.vd, 0, sum);
        clear_prefixes();
        return true;
    }
    case VfpuOpcode::Vf2h: {
        // Two source lanes collapse into one: the low half of the result is the
        // first float converted to binary16, the high half the second.
        const int pairs = std::max(1, static_cast<int>(size) / 2);
        for (int pair = 0; pair < pairs; ++pair) {
            const std::uint32_t low = float_to_half_bits(read_lane(instruction.vs, static_cast<std::uint8_t>(pair * 2)));
            const std::uint32_t high = static_cast<std::uint32_t>(
                float_to_half_bits(read_lane(instruction.vs, static_cast<std::uint8_t>(pair * 2 + 1))));
            vfpu_.set_bits(expand_index(instruction.vd, pair, pairs), low | (high << 16));
        }
        clear_prefixes();
        return true;
    }
    case VfpuOpcode::Vh2f: {
        const int words = std::max(1, static_cast<int>(size));
        const int outputs = words * 2;
        for (int lane = 0; lane < outputs; ++lane) {
            const std::uint32_t word = vfpu_.bits(vfpu_lane_index(instruction.vs, lane / 2));
            const auto half = static_cast<std::uint16_t>((word >> (16 * (lane % 2))) & 0xFFFFu);
            vfpu_.set_bits(expand_index(instruction.vd, lane, outputs), float_bits(half_bits_to_float(half)));
        }
        clear_prefixes();
        return true;
    }
    case VfpuOpcode::Vuc2ifs:
    case VfpuOpcode::Vc2i: {
        const std::uint32_t packed = vfpu_.bits(vfpu_lane_index(instruction.vs, 0));
        for (int lane = 0; lane < 4; ++lane) {
            const std::uint32_t byte = (packed >> (8 * lane)) & 0xFFu;
            const std::uint32_t value = instruction.opcode == VfpuOpcode::Vuc2ifs
                                            ? ((byte << 23) | (byte << 15) | (byte << 7) | (byte >> 1))
                                            : (byte << 24);
            vfpu_.set_bits(expand_index(instruction.vd, lane, 4), value);
        }
        clear_prefixes();
        return true;
    }
    case VfpuOpcode::Vus2i:
    case VfpuOpcode::Vs2i: {
        const int words = std::max(1, static_cast<int>(size));
        const int outputs = words * 2;
        for (int lane = 0; lane < outputs; ++lane) {
            const std::uint32_t word = vfpu_.bits(vfpu_lane_index(instruction.vs, lane / 2));
            const std::uint32_t half = (word >> (16 * (lane % 2))) & 0xFFFFu;
            const std::uint32_t value = instruction.opcode == VfpuOpcode::Vus2i ? ((half << 15) & 0x7FFFFFFFu)
                                                                                : (half << 16);
            vfpu_.set_bits(expand_index(instruction.vd, lane, outputs), value);
        }
        clear_prefixes();
        return true;
    }
    case VfpuOpcode::Vi2uc:
    case VfpuOpcode::Vi2c: {
        std::uint32_t packed = 0;
        for (int lane = 0; lane < 4; ++lane) {
            const std::uint32_t value = vfpu_.bits(vfpu_lane_index(instruction.vs, lane));
            const std::uint32_t byte = instruction.opcode == VfpuOpcode::Vi2uc
                                           ? ((value & 0x80000000u) ? 0u : ((value >> 23) & 0xFFu))
                                           : ((value >> 24) & 0xFFu);
            packed |= byte << (8 * lane);
        }
        vfpu_.set_bits(expand_index(instruction.vd, 0, 1), packed);
        clear_prefixes();
        return true;
    }
    case VfpuOpcode::Vi2us:
    case VfpuOpcode::Vi2s: {
        const int pairs = std::max(1, static_cast<int>(size) / 2);
        for (int pair = 0; pair < pairs; ++pair) {
            const std::uint32_t low = vfpu_.bits(vfpu_lane_index(instruction.vs, pair * 2));
            const std::uint32_t high = vfpu_.bits(vfpu_lane_index(instruction.vs, pair * 2 + 1));
            std::uint32_t low_half = 0;
            std::uint32_t high_half = 0;
            if (instruction.opcode == VfpuOpcode::Vi2us) {
                low_half = (low & 0x80000000u) ? 0u : ((low >> 15) & 0xFFFFu);
                high_half = (high & 0x80000000u) ? 0u : ((high >> 15) & 0xFFFFu);
            } else {
                low_half = (low >> 16) & 0xFFFFu;
                high_half = (high >> 16) & 0xFFFFu;
            }
            vfpu_.set_bits(expand_index(instruction.vd, pair, pairs), low_half | (high_half << 16));
        }
        clear_prefixes();
        return true;
    }
    case VfpuOpcode::Vrnds: {
        rng_state_ = vfpu_.bits(vfpu_lane_index(instruction.vs, 0)) | 1u;
        clear_prefixes();
        return true;
    }
    case VfpuOpcode::Vrndi:
    case VfpuOpcode::Vrndf1:
    case VfpuOpcode::Vrndf2: {
        for (std::uint8_t lane = 0; lane < size; ++lane) {
            const std::uint32_t value = next_random();
            std::uint32_t bits = value;
            if (instruction.opcode == VfpuOpcode::Vrndf1) bits = 0x3F800000u | (value & 0x007FFFFFu);
            if (instruction.opcode == VfpuOpcode::Vrndf2) bits = 0x40000000u | (value & 0x007FFFFFu);
            vfpu_.set_bits(vfpu_lane_index(instruction.vd, lane), bits);
        }
        clear_prefixes();
        return true;
    }
    case VfpuOpcode::Vmtvc:
    case VfpuOpcode::Vmfvc: {
        // The control file stores one byte per vector lane, so a transfer packs
        // the low byte of each of the four lanes into a single control word.
        const int control_index = static_cast<int>(instruction.immediate) & 0xF;
        if (instruction.opcode == VfpuOpcode::Vmtvc) {
            std::uint32_t packed = 0;
            for (int lane = 0; lane < 4; ++lane) {
                packed |= (vfpu_.bits(vfpu_lane_index(instruction.vs, static_cast<std::uint8_t>(lane))) & 0xFFu)
                          << (8 * lane);
            }
            vfpu_.set_control(control_index, packed);
        } else {
            const std::uint32_t packed = vfpu_.control(control_index);
            for (int lane = 0; lane < 4; ++lane) {
                vfpu_.set_bits(vfpu_lane_index(instruction.vd, static_cast<std::uint8_t>(lane)),
                               (packed >> (8 * lane)) & 0xFFu);
            }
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
