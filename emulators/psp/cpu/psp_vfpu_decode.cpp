#include "psp_vfpu_decode.h"

#include <algorithm>

namespace vr::psp {
namespace {

constexpr std::uint8_t size_bit_a(std::uint32_t word) { return (word >> 7) & 1u; }
constexpr std::uint8_t size_bit_b(std::uint32_t word) { return (word >> 15) & 1u; }

[[nodiscard]] VectorAddress address_from_field(std::uint32_t field) {
    return VectorAddress{
        static_cast<std::uint8_t>((field >> 5) & 3u),
        static_cast<std::uint8_t>((field >> 2) & 7u),
        static_cast<std::uint8_t>(field & 3u),
    };
}

[[nodiscard]] VectorOperand operand(std::uint32_t word, int shift, std::uint8_t size, bool transposed = false) {
    const std::uint32_t field = (word >> shift) & 0x7Fu;
    return VectorOperand{address_from_field(field), size, transposed};
}

[[nodiscard]] std::uint8_t vector_size(std::uint32_t word) {
    return static_cast<std::uint8_t>(1u + size_bit_a(word) + 2u * size_bit_b(word));
}

[[nodiscard]] MatrixSize matrix_size(std::uint32_t word) {
    const auto value = static_cast<std::uint8_t>(2u + size_bit_a(word) + size_bit_b(word));
    switch (value) {
    case 3: return MatrixSize::Three;
    case 4: return MatrixSize::Four;
    default: return MatrixSize::Two;
    }
}

struct Named { VfpuOpcode opcode; const char* name; };

VfpuInstruction make(std::uint32_t word, Named named, std::uint8_t size) {
    VfpuInstruction out{};
    out.opcode = named.opcode;
    out.name = named.name;
    out.valid = named.opcode != VfpuOpcode::Invalid;
    out.vd = operand(word, 0, size);
    out.vs = operand(word, 8, size);
    out.vt = operand(word, 16, size);
    return out;
}

} // namespace

int vfpu_register_index(std::uint32_t field) {
    const std::uint32_t column = (field >> 5) & 3u;
    const std::uint32_t matrix = (field >> 2) & 7u;
    const std::uint32_t row = field & 3u;
    return static_cast<int>(column * 32u + matrix * 4u + row);
}

int vfpu_lane_index(const VectorOperand& operand, int lane) {
    const int size = std::max(1, static_cast<int>(operand.size));
    const int wrapped = lane % size;
    if (operand.transposed) {
        const int column = (operand.base.column + wrapped) % 4;
        return column * 32 + operand.base.matrix * 4 + operand.base.row;
    }
    const int row = operand.base.row + wrapped;
    const int matrix = operand.base.matrix + row / 4;
    return operand.base.column * 32 + matrix * 4 + (row % 4);
}

int vector_size_lanes(VectorSize size) { return static_cast<int>(size); }

VfpuSourcePrefix decode_source_prefix(std::uint32_t word) {
    VfpuSourcePrefix prefix{};
    for (int lane = 0; lane < 4; ++lane) {
        const std::uint32_t field = (word >> (lane * 5)) & 0x1Fu;
        prefix.swizzle[lane] = static_cast<std::uint8_t>(field & 3u);
        prefix.absolute[lane] = (field & 0x04u) != 0;
        prefix.negate[lane] = (field & 0x08u) != 0;
        prefix.constant[lane] = (field & 0x10u) != 0;
    }
    return prefix;
}

VfpuDestPrefix decode_dest_prefix(std::uint32_t word) {
    VfpuDestPrefix prefix{};
    for (int lane = 0; lane < 4; ++lane) {
        const std::uint32_t field = (word >> (lane * 5)) & 0x1Fu;
        prefix.saturation[lane] = static_cast<std::uint8_t>(field & 3u);
        prefix.write_mask[lane] = (field & 0x04u) == 0;
    }
    return prefix;
}

std::optional<VfpuInstruction> decode_vfpu(std::uint32_t word) {
    const std::uint32_t primary = (word >> 26) & 0x3Fu;
    const std::uint8_t size = vector_size(word);

    if (primary == 0x18u) {
        switch ((word >> 23) & 7u) {
        case 0: return make(word, {VfpuOpcode::VAdd, "vadd"}, size);
        case 1: return make(word, {VfpuOpcode::VSub, "vsub"}, size);
        case 2: return make(word, {VfpuOpcode::VSbn, "vsbn"}, size);
        case 7: return make(word, {VfpuOpcode::VDiv, "vdiv"}, size);
        default: return std::nullopt;
        }
    }
    if (primary == 0x19u) {
        switch ((word >> 23) & 7u) {
        case 0: return make(word, {VfpuOpcode::VMul, "vmul"}, size);
        case 1: return make(word, {VfpuOpcode::VDot, "vdot"}, size);
        case 2: return make(word, {VfpuOpcode::VScl, "vscl"}, size);
        case 4: return make(word, {VfpuOpcode::VHdp, "vhdp"}, size);
        case 5: return make(word, {VfpuOpcode::VCrs, "vcrs"}, size);
        case 6: return make(word, {VfpuOpcode::VDet, "vdet"}, size);
        default: return std::nullopt;
        }
    }
    if (primary == 0x1Bu) {
        switch ((word >> 23) & 7u) {
        case 0: return make(word, {VfpuOpcode::VCmp, "vcmp"}, size);
        case 2: return make(word, {VfpuOpcode::VMin, "vmin"}, size);
        case 3: return make(word, {VfpuOpcode::VMax, "vmax"}, size);
        case 5: return make(word, {VfpuOpcode::VScmp, "vscmp"}, size);
        case 6: return make(word, {VfpuOpcode::VSge, "vsge"}, size);
        case 7: return make(word, {VfpuOpcode::VSlt, "vslt"}, size);
        default: return std::nullopt;
        }
    }
    if (primary == 0x34u) {
        const std::uint32_t sub = (word >> 21) & 0x1Fu;
        const std::uint32_t inner = (word >> 16) & 0x1Fu;
        if (sub == 0u) {
            struct Named2 { VfpuOpcode opcode; const char* name; };
            static const Named2 singleSource[32] = {
                {VfpuOpcode::VMov, "vmov"}, {VfpuOpcode::VAbs, "vabs"}, {VfpuOpcode::VNeg, "vneg"},
                {VfpuOpcode::VIdt, "vidt"}, {VfpuOpcode::VSat0, "vsat0"}, {VfpuOpcode::VSat1, "vsat1"},
                {VfpuOpcode::VZero, "vzero"}, {VfpuOpcode::VOne, "vone"},
                {VfpuOpcode::Invalid, "invalid"}, {VfpuOpcode::Invalid, "invalid"},
                {VfpuOpcode::VRcp, "vrcp"}, {VfpuOpcode::VRsq, "vrsq"}, {VfpuOpcode::VSin, "vsin"},
                {VfpuOpcode::VCos, "vcos"}, {VfpuOpcode::VExp2, "vexp2"}, {VfpuOpcode::VLog2, "vlog2"},
                {VfpuOpcode::VSqrt, "vsqrt"}, {VfpuOpcode::VAsin, "vasin"}, {VfpuOpcode::VnRcp, "vnrcp"},
                {VfpuOpcode::Invalid, "invalid"}, {VfpuOpcode::VnSin, "vnsin"},
                {VfpuOpcode::Invalid, "invalid"}, {VfpuOpcode::VRexp2, "vrexp2"},
            };
            if (inner >= 24u) return std::nullopt;
            VfpuInstruction out = make(word, {singleSource[inner].opcode, singleSource[inner].name}, size);
            // Single-source operations address the source with five bits: a matrix
            // and a row, with the column fixed at zero.
            out.vs = VectorOperand{VectorAddress{0, static_cast<std::uint8_t>((word >> 18) & 7u),
                                                 static_cast<std::uint8_t>((word >> 16) & 3u)}, size, false};
            out.vt = out.vs;
            out.dest_is_constant = (word & 0x10000u) != 0;
            if (out.dest_is_constant) {
                out.constant_index = static_cast<std::uint8_t>((word >> 16) & 0x1Fu);
            }
            return out.valid ? std::optional<VfpuInstruction>(out) : std::nullopt;
        }
        if (sub == 1u) {
            switch (inner) {
            case 0: return make(word, {VfpuOpcode::Vrnds, "vrnds"}, size);
            case 1: return make(word, {VfpuOpcode::Vrndi, "vrndi"}, size);
            case 2: return make(word, {VfpuOpcode::Vrndf1, "vrndf1"}, size);
            case 3: return make(word, {VfpuOpcode::Vrndf2, "vrndf2"}, size);
            case 18: return make(word, {VfpuOpcode::Vf2h, "vf2h"}, size);
            case 19: return make(word, {VfpuOpcode::Vh2f, "vh2f"}, size);
            case 22: return make(word, {VfpuOpcode::VSbz, "vsbz"}, size);
            case 23: return make(word, {VfpuOpcode::VLgb, "vlgb"}, size);
            case 24: return make(word, {VfpuOpcode::Vuc2ifs, "vuc2ifs"}, size);
            case 25: return make(word, {VfpuOpcode::Vc2i, "vc2i"}, size);
            case 26: return make(word, {VfpuOpcode::Vus2i, "vus2i"}, size);
            case 27: return make(word, {VfpuOpcode::Vs2i, "vs2i"}, size);
            case 28: return make(word, {VfpuOpcode::Vi2uc, "vi2uc"}, size);
            case 29: return make(word, {VfpuOpcode::Vi2c, "vi2c"}, size);
            case 30: return make(word, {VfpuOpcode::Vi2us, "vi2us"}, size);
            case 31: return make(word, {VfpuOpcode::Vi2s, "vi2s"}, size);
            default: return std::nullopt;
            }
        }
        if (sub == 2u) {
            switch (inner) {
            case 0: return make(word, {VfpuOpcode::Vsrt1, "vsrt1"}, size);
            case 1: return make(word, {VfpuOpcode::Vsrt2, "vsrt2"}, size);
            case 2: return make(word, {VfpuOpcode::Vbfy1, "vbfy1"}, size);
            case 3: return make(word, {VfpuOpcode::Vbfy2, "vbfy2"}, size);
            case 4: return make(word, {VfpuOpcode::Vocp, "vocp"}, size);
            case 5: return make(word, {VfpuOpcode::Vsocp, "vsocp"}, size);
            case 6: return make(word, {VfpuOpcode::Vfad, "vfad"}, size);
            case 7: return make(word, {VfpuOpcode::Vavg, "vavg"}, size);
            case 8: return make(word, {VfpuOpcode::Vsrt3, "vsrt3"}, size);
            case 9: return make(word, {VfpuOpcode::Vsrt4, "vsrt4"}, size);
            case 10: return make(word, {VfpuOpcode::Vsgn, "vsgn"}, size);
            case 16:
            case 17: {
                // The control transfers live in this slot and move whole quads.
                // One field names the vector register, the other names the
                // control register; the low byte of the field is the register.
                const bool write = inner == 17u;
                VfpuInstruction out{};
                out.opcode = write ? VfpuOpcode::Vmtvc : VfpuOpcode::Vmfvc;
                out.name = write ? "vmtvc" : "vmfvc";
                out.valid = true;
                out.immediate = static_cast<std::int16_t>(write ? (word & 0xFFu) : ((word >> 8) & 0xFFu));
                if (write) {
                    out.vs = VectorOperand{address_from_field((word >> 8) & 0x7Fu), 4, false};
                    out.vd = out.vs;
                } else {
                    out.vd = VectorOperand{address_from_field(word & 0x7Fu), 4, false};
                    out.vs = out.vd;
                }
                return out;
            }
            default: return std::nullopt;
            }
        }
        if (sub == 3u) {
            VfpuInstruction out = make(word, {VfpuOpcode::Vcst, "vcst"}, size);
            out.dest_is_constant = true;
            out.constant_index = static_cast<std::uint8_t>(inner);
            return out;
        }
        switch (sub) {
        case 8: return make(word, {VfpuOpcode::Vf2in, "vf2in"}, size);
        case 9: return make(word, {VfpuOpcode::Vf2iz, "vf2iz"}, size);
        case 10: return make(word, {VfpuOpcode::Vf2iu, "vf2iu"}, size);
        case 11: return make(word, {VfpuOpcode::Vf2id, "vf2id"}, size);
        case 12: return make(word, {VfpuOpcode::Vi2f, "vi2f"}, size);
        case 13: return make(word, {VfpuOpcode::Vcmov, "vcmov"}, size);
        case 24:
        case 25:
        case 26:
        case 27:
        case 28:
        case 29:
        case 30:
        case 31: {
            // The whole eight-bit immediate is the target exponent.
            VfpuInstruction out = make(word, {VfpuOpcode::Vwbn, "vwbn"}, size);
            out.has_immediate = true;
            out.immediate = static_cast<std::int16_t>((word >> 16) & 0xFFu);
            return out;
        }
        default: return std::nullopt;
        }
    }
    if (primary == 0x37u) {
        const std::uint32_t sub = (word >> 23) & 7u;
        VfpuInstruction out = make(word, {VfpuOpcode::Vpfxs, "vpfxs"}, size);
        out.has_immediate = true;
        out.immediate = static_cast<std::int16_t>(word & 0xFFFFu);
        switch (sub) {
        case 0: out.opcode = VfpuOpcode::Vpfxs; out.name = "vpfxs"; return out;
        case 1: out.opcode = VfpuOpcode::Vpfxs; out.name = "vpfxs"; return out;
        case 2: out.opcode = VfpuOpcode::Vpfxt; out.name = "vpfxt"; return out;
        case 3: out.opcode = VfpuOpcode::Vpfxt; out.name = "vpfxt"; return out;
        case 4: out.opcode = VfpuOpcode::Vpfxd; out.name = "vpfxd"; return out;
        case 5: out.opcode = VfpuOpcode::Vpfxd; out.name = "vpfxd"; return out;
        case 6: out.opcode = VfpuOpcode::Viim; out.name = "viim.s"; return out;
        case 7: out.opcode = VfpuOpcode::Vfim; out.name = "vfim.s"; return out;
        default: return std::nullopt;
        }
    }
    if (primary == 0x3Cu) {
        const std::uint32_t sub = (word >> 21) & 0x1Fu;
        switch (sub) {
        case 0:
        case 1:
        case 2:
        case 3: {
            VfpuInstruction out = make(word, {VfpuOpcode::Vmmul, "vmmul"}, size);
            out.matrix_size = matrix_size(word);
            out.vd = operand(word, 0, 4, false);
            out.vs = operand(word, 8, 4, true);
            out.vt = operand(word, 16, 4, false);
            return out;
        }
        case 4:
        case 5:
        case 6:
        case 7:
        case 8:
        case 9:
        case 10:
        case 11:
        case 12:
        case 13:
        case 14:
        case 15: {
            // Transform: the vector size lives in bits 23 and 24.
            const std::uint32_t d = (word >> 23) & 3u;
            const std::uint8_t lanes = static_cast<std::uint8_t>(2u + (d & 1u) + 2u * ((d >> 1) & 1u));
            const std::uint8_t suffix = size;
            VfpuInstruction out = make(word, {VfpuOpcode::Vtfm4, "vtfm4"}, lanes);
            out.matrix_size = MatrixSize::Four;
            if (lanes == 2) {
                out.opcode = suffix + 1 == lanes ? VfpuOpcode::Vhtfm2 : VfpuOpcode::Vtfm2;
                out.matrix_size = MatrixSize::Two;
            } else if (lanes == 3) {
                out.opcode = suffix + 1 == lanes ? VfpuOpcode::Vhtfm3 : VfpuOpcode::Vtfm3;
                out.matrix_size = MatrixSize::Three;
            } else if (lanes == 4) {
                out.opcode = suffix + 1 == lanes ? VfpuOpcode::Vhtfm4 : VfpuOpcode::Vtfm4;
                out.matrix_size = MatrixSize::Four;
            } else {
                return std::nullopt;
            }
            out.homogeneous = (out.opcode == VfpuOpcode::Vhtfm2 || out.opcode == VfpuOpcode::Vhtfm3 ||
                                out.opcode == VfpuOpcode::Vhtfm4);
            out.name = out.opcode == VfpuOpcode::Vhtfm2 ? "vhtfm2" : out.opcode == VfpuOpcode::Vtfm2 ? "vtfm2"
                     : out.opcode == VfpuOpcode::Vhtfm3 ? "vhtfm3" : out.opcode == VfpuOpcode::Vtfm3 ? "vtfm3"
                     : out.opcode == VfpuOpcode::Vhtfm4 ? "vhtfm4" : "vtfm4";
            out.vd = operand(word, 0, lanes);
            out.vs = operand(word, 8, 4, true);
            out.vt = operand(word, 16, lanes);
            return out;
        }
        case 16:
        case 17:
        case 18:
        case 19: {
            VfpuInstruction out = make(word, {VfpuOpcode::Vmscl, "vmscl"}, size);
            out.matrix_size = matrix_size(word);
            return out;
        }
        case 20:
        case 21:
        case 22:
        case 23: {
            // vcrsp.t and vqmul.q share this opcode; the vector size picks one.
            const bool quaternion = size == 4u;
            VfpuInstruction out = quaternion ? make(word, {VfpuOpcode::Vqmul, "vqmul.q"}, 4)
                                             : make(word, {VfpuOpcode::Vcrsp, "vcrsp.t"}, 3);
            out.matrix_size = matrix_size(word);
            return out;
        }
        case 28: {
            VfpuInstruction out = make(word, {VfpuOpcode::Vmmov, "vmmov"}, 4);
            out.matrix_size = matrix_size(word);
            return out;
        }
        case 29: {
            // Rotation row: the angle is one lane of vs and bits 20..16 decide
            // which output lanes carry sine, cosine or zero.
            VfpuInstruction out = make(word, {VfpuOpcode::Vrot, "vrot"}, size);
            out.matrix_size = matrix_size(word);
            out.has_immediate = true;
            out.immediate = static_cast<std::int16_t>((word >> 16) & 0x1Fu);
            out.vs = VectorOperand{out.vs.base, 1, false};
            return out;
        }
        case 30: {
            VfpuInstruction out = make(word, {VfpuOpcode::VMidt, "vmidt"}, 4);
            out.matrix_size = matrix_size(word);
            return out;
        }
        case 31: {
            VfpuInstruction out = make(word, {VfpuOpcode::VMzero, "vmzero"}, 4);
            out.matrix_size = matrix_size(word);
            return out;
        }
        default: return std::nullopt;
        }
    }
    if (primary == 0x32u || primary == 0x36u || primary == 0x3Au || primary == 0x3Eu) {
        VfpuInstruction out = primary == 0x32u || primary == 0x36u
                                  ? make(word, {primary == 0x32u ? VfpuOpcode::LvS : VfpuOpcode::LvQ,
                                                primary == 0x32u ? "lv.s" : "lv.q"}, size)
                                  : make(word, {primary == 0x3Au ? VfpuOpcode::SvS : VfpuOpcode::SvQ,
                                                primary == 0x3Au ? "sv.s" : "sv.q"}, size);
        out.gpr_base = static_cast<std::uint8_t>((word >> 21) & 0x1Fu);
        out.offset = static_cast<std::int16_t>(word & 0xFFFCu);
        if (primary == 0x3Eu || primary == 0x36u) out.write_back = (word & 2u) ? 1u : 0u;
        // The vector register lives in the vt field for loads/stores, always quad
        // for the .q forms and single for the scalar forms.
        out.vt = operand(word, 16, static_cast<std::uint8_t>(primary == 0x36u || primary == 0x3Eu ? 4 : 1));
        return out;
    }
    if (primary == 0x3Fu) return make(word, {VfpuOpcode::Vflush, "vflush"}, 1);
    return std::nullopt;
}

} // namespace vr::psp
