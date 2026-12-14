#pragma once

#include <cstdint>
#include <optional>

namespace vr::psp {

// Allegrex VFPU instruction decode.
//
// VFPU words are the coprocessor-2 group: bits 31..26 select the primary opcode
// and the low bits carry 7-bit vector register fields plus the size and
// transpose flags. This module turns a word into an opcode, the operand
// addresses and the size, so the CPU and the interpreter share one decoder.

enum class VectorSize : std::uint8_t { Single = 1, Pair = 2, Triple = 3, Quad = 4 };
enum class MatrixSize : std::uint8_t { Two = 2, Three = 3, Four = 4 };

// A 7-bit VFPU register field. Element registers S0..S127 are addressed as
// column * 32 + matrix * 4 + row.
struct VectorAddress {
    std::uint8_t column{0};
    std::uint8_t matrix{0};
    std::uint8_t row{0};
};

struct VectorOperand {
    VectorAddress base{};
    std::uint8_t size{4};
    bool transposed{false};
};

enum class VfpuOpcode : std::uint8_t {
    Invalid,
    VAdd, VSub, VSbn, VDiv,
    VMul, VDot, VScl, VHdp, VCrs, VDet,
    VCmp, VMin, VMax, VScmp, VSge, VSlt,
    VMov, VAbs, VNeg, VIdt, VSat0, VSat1, VZero, VOne,
    VRcp, VRsq, VSin, VCos, VExp2, VLog2, VSqrt, VAsin,
    VnRcp, VnSin, VRexp2,
    Vcst, Vf2in, Vf2iz, Vf2iu, Vf2id, Vi2f, Vcmov, Vwbn,
    VMmov, VMidt, VMzero, VMone,
    Vf2h, Vh2f, VSbz, VLgb, Vuc2ifs, Vc2i, Vus2i, Vs2i,
    Vi2uc, Vi2c, Vi2us, Vi2s,
    Vrnds, Vrndi, Vrndf1, Vrndf2,
    Vmmul, Vtfm2, Vtfm3, Vtfm4, Vhtfm2, Vhtfm3, Vhtfm4,
    Vmscl, Vcrsp, Vqmul, Vmmov, Vrot,
    Vsrt1, Vsrt2, Vbfy1, Vbfy2, Vocp, Vsocp, Vfad, Vavg, Vsrt3, Vsrt4, Vsgn,
    Vt4444, Vt5551, Vt5650,
    Vpfxs, Vpfxt, Vpfxd, Viim, Vfim,
    LvS, LvQ, SvS, SvQ,
    Vflush, Vsync, Vnop,
    Vmtvc, Vmfvc,
};

// One decoded VFPU instruction.
struct VfpuInstruction {
    VfpuOpcode opcode{VfpuOpcode::Invalid};
    const char* name{"invalid"};
    VectorOperand vd{};
    VectorOperand vs{};
    VectorOperand vt{};
    MatrixSize matrix_size{MatrixSize::Two};
    bool homogeneous{false};
    // Conditional moves: set when the move happens on a clear condition bit.
    bool when_false{false};
    bool dest_is_constant{false};
    std::uint8_t constant_index{0};
    std::int16_t immediate{0};
    bool has_immediate{false};
    // Memory operations address GPR[gpr_base] + offset.
    std::uint8_t gpr_base{0};
    std::int16_t offset{0};
    // True for words the decoder maps to a named but unimplemented operation.
    bool valid{false};
};

// Source-side prefix (vpfxs / vpfxt): per-lane swizzle, sign and constant flags.
struct VfpuSourcePrefix {
    std::uint8_t swizzle[4]{0, 1, 2, 3};
    bool absolute[4]{false, false, false, false};
    bool negate[4]{false, false, false, false};
    bool constant[4]{false, false, false, false};
};

// Destination-side prefix (vpfxd): saturation modes and the write mask.
struct VfpuDestPrefix {
    std::uint8_t saturation[4]{0, 0, 0, 0};
    bool write_mask[4]{true, true, true, true};
};

[[nodiscard]] std::optional<VfpuInstruction> decode_vfpu(std::uint32_t word);
[[nodiscard]] int vfpu_lane_index(const VectorOperand& operand, int lane);
[[nodiscard]] int vfpu_register_index(std::uint32_t field);
[[nodiscard]] VfpuSourcePrefix decode_source_prefix(std::uint32_t word);
[[nodiscard]] VfpuDestPrefix decode_dest_prefix(std::uint32_t word);
[[nodiscard]] int vector_size_lanes(VectorSize size);

} // namespace vr::psp
