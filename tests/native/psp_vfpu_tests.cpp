#include "cpu/psp_vfpu_decode.h"
#include "test_store.h"
#include "cpu/psp_vfpu_exec.h"
#include "memory/psp_memory.h"

#include <cmath>
#include <cstdint>
#include <iostream>

namespace {

int failures = 0;

void expect(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << "\n";
        ++failures;
    }
}

vr::psp::VectorAddress address(int column, int matrix, int row) {
    return vr::psp::VectorAddress{static_cast<std::uint8_t>(column), static_cast<std::uint8_t>(matrix),
                                  static_cast<std::uint8_t>(row)};
}

std::uint32_t field(vr::psp::VectorAddress value) {
    return (static_cast<std::uint32_t>(value.column) << 5) | (static_cast<std::uint32_t>(value.matrix) << 2) |
           static_cast<std::uint32_t>(value.row);
}

// Builds a three-operand vector word with the given size suffix bits.
std::uint32_t word3(std::uint32_t primary, std::uint32_t sub, vr::psp::VectorAddress vd, vr::psp::VectorAddress vs,
                    vr::psp::VectorAddress vt, int lanes) {
    const std::uint32_t a = (lanes == 2 || lanes == 4) ? 1u : 0u;
    const std::uint32_t b = (lanes >= 3) ? 1u : 0u;
    return (primary << 26) | (sub << 23) | (field(vt) << 16) | (b << 15) | (field(vs) << 8) | (a << 7) | field(vd);
}

} // namespace

int main() {
    using namespace vr::psp;

    // vadd.q S000, S100, S200.
    const auto add = decode_vfpu(word3(0x18u, 0u, address(0, 0, 0), address(1, 0, 0), address(2, 0, 0), 4));
    expect(add.has_value(), "vadd decodes");
    expect(add->opcode == VfpuOpcode::VAdd, "vadd opcode");
    expect(add->vd.size == 4, "vadd size is quad");
    expect(add->vd.base.column == 0 && add->vs.base.column == 1 && add->vt.base.column == 2, "vadd operand columns");
    expect(vfpu_lane_index(add->vd, 2) == 2, "quad lane 2 of column 0 maps to row 2");
    expect(vfpu_lane_index(add->vs, 0) == 32, "S100 is index 32");

    Vfpu vfpu;
    vfpu.reset();
    PspMemory memory;
    VfpuExecutor executor(vfpu);
    for (int lane = 0; lane < 4; ++lane) {
        vfpu.set_s(vfpu_lane_index(add->vs, lane), static_cast<float>(lane + 1));
        vfpu.set_s(vfpu_lane_index(add->vt, lane), static_cast<float>((lane + 1) * 10));
    }
    expect(executor.execute(*add, 0x1000u), "vadd executes");
    for (int lane = 0; lane < 4; ++lane) {
        expect(vfpu.s(vfpu_lane_index(add->vd, lane)) == static_cast<float>((lane + 1) * 11), "vadd lane result");
    }

    // vsub.t S010, S110, S210 must wrap into the next matrix at lane 3.
    const auto sub = decode_vfpu(word3(0x18u, 1u, address(0, 0, 1), address(1, 0, 1), address(2, 0, 1), 3));
    expect(sub.has_value() && sub->opcode == VfpuOpcode::VSub, "vsub decodes");
    expect(sub->vd.size == 3, "vsub size is triple");
    expect(vfpu_lane_index(sub->vd, 0) == 1, "S010 is index 1");
    expect(vfpu_lane_index(sub->vd, 3) == 1, "lane index wraps by declared size");
    VectorOperand spanning{VectorAddress{0, 0, 2}, 3, false};
    expect(vfpu_lane_index(spanning, 2) == 4, "row wrap moves into the next matrix");

    vfpu.set_s(33, 5.0f);
    vfpu.set_s(65, 2.0f);
    expect(executor.execute(*sub, 0x1004u), "vsub executes");
    expect(vfpu.s(1) == 3.0f, "vsub lane 0");

    // vdot.q S000, S100, S200.
    const auto dot = decode_vfpu(word3(0x19u, 1u, address(0, 0, 0), address(1, 0, 0), address(2, 0, 0), 4));
    expect(dot.has_value() && dot->opcode == VfpuOpcode::VDot, "vdot decodes");
    for (int lane = 0; lane < 4; ++lane) {
        vfpu.set_s(vfpu_lane_index(dot->vs, lane), 2.0f);
        vfpu.set_s(vfpu_lane_index(dot->vt, lane), 3.0f);
    }
    expect(executor.execute(*dot, 0x1008u), "vdot executes");
    expect(vfpu.s(vfpu_lane_index(dot->vd, 0)) == 24.0f, "vdot accumulates four lanes");

    // vcst.q S000, C4 gives 3.0.
    const std::uint32_t cst_word = (0x34u << 26) | (3u << 21) | (4u << 16) | (1u << 15) | (1u << 7);
    const auto cst = decode_vfpu(cst_word);
    expect(cst.has_value() && cst->opcode == VfpuOpcode::Vcst && cst->constant_index == 4, "vcst decodes");
    expect(executor.execute(*cst, 0x100Cu), "vcst executes");
    expect(vfpu.s(0) == 3.0f && vfpu.s(3) == 3.0f, "vcst writes the constant table entry");

    // vmmul.q M000, M100, M200 leaves the identity in place when multiplied by itself.
    const std::uint32_t vmmul_word = (0x3Cu << 26) | (8u << 16) | (1u << 15) | (4u << 8) | (1u << 7);
    const auto mmul = decode_vfpu(vmmul_word);
    expect(mmul.has_value() && mmul->opcode == VfpuOpcode::Vmmul, "vmmul decodes");
    expect(mmul->matrix_size == MatrixSize::Four, "vmmul is 4x4");
    for (int column = 0; column < 4; ++column) {
        for (int row = 0; row < 4; ++row) {
            const float value = (column == row) ? 1.0f : 0.0f;
            vfpu.set_s(column * 32 + 1 * 4 + row, value);
            vfpu.set_s(column * 32 + 2 * 4 + row, value);
        }
    }
    expect(executor.execute(*mmul, 0x1010u), "vmmul executes");
    for (int column = 0; column < 4; ++column) {
        for (int row = 0; row < 4; ++row) {
            expect(vfpu.s(column * 32 + row) == ((column == row) ? 1.0f : 0.0f), "vmmul identity");
        }
    }

    // lv.q S000, 0x10(r4) reads four words.
    const std::uint32_t lvq_word = (0x36u << 26) | (4u << 21) | (0u << 16) | 0x10u;
    const auto lvq = decode_vfpu(lvq_word);
    expect(lvq.has_value() && lvq->opcode == VfpuOpcode::LvQ, "lv.q decodes");
    expect(lvq->gpr_base == 4 && lvq->offset == 0x10, "lv.q addressing fields");
    VR_STORE(memory.write_u32(0x08800000u, 0x3F800000u));
    VR_STORE(memory.write_u32(0x08800004u, 0x40000000u));
    VR_STORE(memory.write_u32(0x08800008u, 0x40400000u));
    VR_STORE(memory.write_u32(0x0880000Cu, 0x40800000u));
    expect(executor.execute(*lvq, 0x1014u, 0x087FFFF0u, &memory), "lv.q executes");
    expect(vfpu.s(0) == 1.0f && vfpu.s(1) == 2.0f && vfpu.s(2) == 3.0f && vfpu.s(3) == 4.0f, "lv.q lane values");

    // vrcp.p S000, S100.
    const std::uint32_t rcp_word = (0x34u << 26) | (16u << 16) | (1u << 15) | (10u << 8) | (1u << 7);
    const auto rcp = decode_vfpu(rcp_word);
    expect(rcp.has_value() && rcp->opcode == VfpuOpcode::VRcp, "vrcp decodes");
    vfpu.set_s(10, 4.0f);
    vfpu.set_s(11, 2.0f);
    expect(vfpu_lane_index(rcp->vs, 0) == 10, "single-source operand uses the vs field");
    expect(executor.execute(*rcp, 0x1018u), "vrcp executes");
    expect(vfpu.s(0) == 0.25f && vfpu.s(1) == 0.5f, "vrcp lanes");

    // The rest of the 0x34 group wires a sub-opcode in bits 25..21 and an inner
    // selector in bits 20..16.
    const auto word34 = [](std::uint32_t sub, std::uint32_t inner, std::uint32_t vd, std::uint32_t vs, int lanes) {
        const std::uint32_t a = (lanes == 2 || lanes == 4) ? 1u : 0u;
        const std::uint32_t b = (lanes >= 3) ? 1u : 0u;
        return (0x34u << 26) | (sub << 21) | (inner << 16) | (b << 15) | (vs << 8) | (a << 7) | vd;
    };
    // The matrix group lives on primary 0x3C; bits 25..21 carry the sub-opcode and
    // the transposed field doubles as part of it for the pair-shared operations.
    const auto word3C = [](std::uint32_t sub, std::uint32_t vt, std::uint32_t vd, std::uint32_t vs, int lanes) {
        const std::uint32_t a = (lanes == 2 || lanes == 4) ? 1u : 0u;
        const std::uint32_t b = (lanes >= 3) ? 1u : 0u;
        return (0x3Cu << 26) | (sub << 21) | (vt << 16) | (b << 15) | (vs << 8) | (a << 7) | vd;
    };
    const int unimplemented_before = executor.unimplemented_count();

    // vbfy1.q S000, S100: pairwise sums and differences.
    const auto bfy1 = decode_vfpu(word34(2u, 2u, 0u, 32u, 4));
    expect(bfy1.has_value() && bfy1->opcode == VfpuOpcode::Vbfy1, "vbfy1 decodes");
    expect(bfy1->vs.size == 4, "vbfy1 is quad");
    vfpu.set_s(32, 1.0f);
    vfpu.set_s(33, 2.0f);
    vfpu.set_s(34, 3.0f);
    vfpu.set_s(35, 4.0f);
    expect(executor.execute(*bfy1, 0x1020u), "vbfy1 executes");
    expect(vfpu.s(0) == 3.0f && vfpu.s(1) == -1.0f && vfpu.s(2) == 7.0f && vfpu.s(3) == -1.0f, "vbfy1 sums and differences");

    // vsrt1.q sorts each adjacent pair into ascending order.
    vfpu.set_s(32, 4.0f);
    vfpu.set_s(33, 3.0f);
    vfpu.set_s(34, 2.0f);
    vfpu.set_s(35, 1.0f);
    const auto srt1 = decode_vfpu(word34(2u, 0u, 0u, 32u, 4));
    expect(srt1.has_value() && srt1->opcode == VfpuOpcode::Vsrt1, "vsrt1 decodes");
    expect(executor.execute(*srt1, 0x1024u), "vsrt1 executes");
    expect(vfpu.s(0) == 3.0f && vfpu.s(1) == 4.0f && vfpu.s(2) == 1.0f && vfpu.s(3) == 2.0f, "vsrt1 sorts pairs");

    // vavg.q averages the four lanes, vfad.q sums them.
    vfpu.set_s(32, 2.0f);
    vfpu.set_s(33, 4.0f);
    vfpu.set_s(34, 6.0f);
    vfpu.set_s(35, 8.0f);
    const auto avg = decode_vfpu(word34(2u, 7u, 0u, 32u, 4));
    expect(avg.has_value() && avg->opcode == VfpuOpcode::Vavg, "vavg decodes");
    expect(executor.execute(*avg, 0x1028u), "vavg executes");
    expect(vfpu.s(0) == 5.0f, "vavg averages the lanes");

    // vocp.q complements each lane, vsgn.q normalises each lane to its sign.
    vfpu.set_s(32, 0.25f);
    vfpu.set_s(33, 0.5f);
    vfpu.set_s(34, 0.75f);
    vfpu.set_s(35, 1.0f);
    const auto ocp = decode_vfpu(word34(2u, 4u, 0u, 32u, 4));
    expect(ocp.has_value() && ocp->opcode == VfpuOpcode::Vocp, "vocp decodes");
    expect(executor.execute(*ocp, 0x102Cu), "vocp executes");
    expect(vfpu.s(0) == 0.75f && vfpu.s(1) == 0.5f && vfpu.s(2) == 0.25f && vfpu.s(3) == 0.0f, "vocp complements the lanes");
    vfpu.set_s(32, -2.0f);
    vfpu.set_s(33, 0.0f);
    vfpu.set_s(34, 3.0f);
    vfpu.set_s(35, -0.5f);
    const auto sgn = decode_vfpu(word34(2u, 10u, 0u, 32u, 4));
    expect(sgn.has_value() && sgn->opcode == VfpuOpcode::Vsgn, "vsgn decodes");
    expect(executor.execute(*sgn, 0x1030u), "vsgn executes");
    expect(vfpu.s(0) == -1.0f && vfpu.s(1) == 0.0f && vfpu.s(2) == 1.0f && vfpu.s(3) == -1.0f, "vsgn normalises signs");

    // vcrsp.t takes the cross product; vqmul.q is the same opcode with a quad size.
    vfpu.set_s(32, 1.0f);
    vfpu.set_s(33, 0.0f);
    vfpu.set_s(34, 0.0f);
    vfpu.set_s(64, 0.0f);
    vfpu.set_s(65, 1.0f);
    vfpu.set_s(66, 0.0f);
    const auto crsp = decode_vfpu(word3C(20u, 64u, 0u, 32u, 3));
    expect(crsp.has_value() && crsp->opcode == VfpuOpcode::Vcrsp, "vcrsp.t decodes");
    expect(executor.execute(*crsp, 0x1034u), "vcrsp.t executes");
    expect(vfpu.s(0) == 0.0f && vfpu.s(1) == 0.0f && vfpu.s(2) == 1.0f, "vcrsp.t cross product");

    vfpu.set_s(32, 0.0f);
    vfpu.set_s(33, 0.0f);
    vfpu.set_s(34, 0.0f);
    vfpu.set_s(35, 1.0f);
    vfpu.set_s(64, 0.0f);
    vfpu.set_s(65, 0.0f);
    vfpu.set_s(66, 0.0f);
    vfpu.set_s(67, 1.0f);
    const auto qmul = decode_vfpu(word3C(20u, 64u, 0u, 32u, 4));
    expect(qmul.has_value() && qmul->opcode == VfpuOpcode::Vqmul, "vqmul.q decodes");
    expect(executor.execute(*qmul, 0x1038u), "vqmul.q executes");
    expect(vfpu.s(0) == 0.0f && vfpu.s(1) == 0.0f && vfpu.s(2) == 0.0f && vfpu.s(3) == 1.0f, "vqmul.q identity");

    // vrot.q with immediate 5 puts sine in lane 0 and cosine in lane 1.
    vfpu.set_s(32, 0.0f);
    const auto rot = decode_vfpu(word3C(29u, 0u, 0u, 32u, 4) | (1u << 16));
    expect(rot.has_value() && rot->opcode == VfpuOpcode::Vrot, "vrot decodes");
    expect(rot->has_immediate && rot->immediate == 1, "vrot carries its five-bit immediate");
    expect(executor.execute(*rot, 0x103Cu), "vrot executes");
    expect(vfpu.s(0) == 0.0f && vfpu.s(1) == 1.0f && vfpu.s(2) == 0.0f && vfpu.s(3) == 0.0f,
           "vrot writes sine then cosine into the destination quad");

    // vf2h.q packs pairs of floats into 16-bit halves.
    vfpu.set_s(32, 1.0f);
    vfpu.set_s(33, 2.0f);
    vfpu.set_s(34, 3.0f);
    vfpu.set_s(35, 4.0f);
    const auto f2h = decode_vfpu(word34(1u, 18u, 0u, 32u, 4));
    expect(f2h.has_value() && f2h->opcode == VfpuOpcode::Vf2h, "vf2h decodes");
    expect(executor.execute(*f2h, 0x1040u), "vf2h executes");
    expect(vfpu.bits(0) == 0x40003C00u && vfpu.bits(1) == 0x44004200u, "vf2h writes binary16 halves");

    // Rounding is to nearest even, and the inverse is exact for representable values.
    vfpu.set_s(32, 0.1f);
    vfpu.set_s(33, -2.5f);
    const auto f2hRound = decode_vfpu(word34(1u, 18u, 0u, 32u, 2));
    expect(f2hRound.has_value(), "vf2h.p decodes");
    expect(executor.execute(*f2hRound, 0x1041u), "vf2h.p executes");
    expect(vfpu.bits(0) == 0xC1002E66u, "vf2h rounds 0.1 and -2.5 to binary16");

    vfpu.set_bits(32, 0xC1002E66u);
    vfpu.set_bits(33, 0u);
    const auto h2f = decode_vfpu(word34(1u, 19u, 0u, 32u, 2));
    expect(h2f.has_value() && h2f->opcode == VfpuOpcode::Vh2f, "vh2f decodes");
    expect(executor.execute(*h2f, 0x1042u), "vh2f executes");
    expect(std::fabs(vfpu.s(0) - 0.0999755859375f) < 1e-9f && vfpu.s(1) == -2.5f &&
               vfpu.s(2) == 0.0f && vfpu.s(3) == 0.0f,
           "vh2f expands binary16 to float");

    // vmtvc packs the low byte of each lane into the named control register.
    vfpu.set_bits(32, 0x00000011u);
    vfpu.set_bits(33, 0x00000022u);
    vfpu.set_bits(34, 0x00000033u);
    vfpu.set_bits(35, 0x00000044u);
    const auto mtvc = decode_vfpu(0xD0510000u | (field(address(1, 0, 0)) << 8) | 0x03u);
    expect(mtvc.has_value() && mtvc->opcode == VfpuOpcode::Vmtvc, "vmtvc decodes");
    expect(mtvc->immediate == 0x03, "vmtvc reads the control register number");
    expect(executor.execute(*mtvc, 0x1044u), "vmtvc executes");
    expect(vfpu.control(3) == 0x44332211u, "vmtvc packs four lane bytes");

    // vmfvc is the inverse.
    const auto mfvc = decode_vfpu(0xD0500000u | (0x03u << 8) | field(address(0, 2, 0)));
    expect(mfvc.has_value() && mfvc->opcode == VfpuOpcode::Vmfvc, "vmfvc decodes");
    expect(mfvc->immediate == 0x03, "vmfvc reads the control register number");
    expect(executor.execute(*mfvc, 0x1045u), "vmfvc executes");
    expect(vfpu.bits(8) == 0x11u && vfpu.bits(9) == 0x22u && vfpu.bits(10) == 0x33u && vfpu.bits(11) == 0x44u,
           "vmfvc unpacks four lane bytes");

    // A prefix reaches the sine lane and every lane except the cosine: the S prefix
    // sign applies to the sine only, and the cosine is always taken from the raw
    // source element. This is the documented hardware behaviour, not a guess.
    const int unimplemented_before_prefix = executor.unimplemented_count();

    const auto make_rot = [&](std::uint32_t immediate) {
        return decode_vfpu(word3C(29u, 0u, 0u, 32u, 4) | (immediate << 16));
    };

    // Unprefixed baseline from a negative angle.
    vfpu.set_s(32, -0.5f);
    const auto plainRot = make_rot(0x01u);
    expect(plainRot.has_value() && plainRot->opcode == VfpuOpcode::Vrot, "vrot decodes");
    expect(executor.execute(*plainRot, 0x1046u), "vrot executes for the prefix comparison");
    const float plain_sine = vfpu.s(0);
    const float plain_cosine = vfpu.s(1);
    expect(plain_sine < 0.0f, "a negative angle gives a negative sine");

    // The S prefix reaches the sine lane: its absolute-value trigger makes that
    // sine positive, while the cosine is still taken from the raw element.
    const auto absolute = decode_vfpu((0x37u << 26) | 0x04u);
    expect(absolute.has_value() && absolute->opcode == VfpuOpcode::Vpfxs, "vpfxs absolute decodes");
    expect(executor.execute(*absolute, 0x1047u), "vpfxs absolute executes");
    const auto prefixedRot = make_rot(0x01u);
    expect(executor.execute(*prefixedRot, 0x1048u), "vrot under a prefix executes");
    expect(vfpu.s(0) > 0.0f && std::fabs(vfpu.s(0) - (-plain_sine)) < 1e-6f,
           "the S prefix reaches the sine lane");
    expect(std::fabs(vfpu.s(1) - plain_cosine) < 1e-6f,
           "the cosine lane ignores the S prefix");
    expect(executor.unimplemented_count() <= unimplemented_before_prefix + 1,
           "a prefixed vrot is modelled, not counted as unimplemented");

    // The D prefix mask never suppresses the cosine lane; every other lane obeys it.
    const auto maskLaneOne = decode_vfpu((0x37u << 26) | (4u << 23) | 0x80u);
    expect(maskLaneOne.has_value() && maskLaneOne->opcode == VfpuOpcode::Vpfxd, "vpfxd decodes");
    expect(executor.execute(*maskLaneOne, 0x1049u), "vpfxd executes");
    const auto maskedRot = make_rot(0x01u);
    expect(executor.execute(*maskedRot, 0x104Au), "vrot under a D prefix executes");
    expect(std::fabs(vfpu.s(1) - plain_cosine) < 1e-6f,
           "the cosine lane ignores the D prefix mask");

    // vi2uc.q keeps the mantissa byte of each lane and clamps negatives to zero.
    vfpu.set_bits(32, 0x7F800000u);
    vfpu.set_bits(33, 0x80000000u);
    vfpu.set_bits(34, 0x00800000u);
    vfpu.set_bits(35, 0x7F000000u);
    const auto i2uc = decode_vfpu(word34(1u, 28u, 0u, 32u, 4));
    expect(i2uc.has_value() && i2uc->opcode == VfpuOpcode::Vi2uc, "vi2uc decodes");
    expect(executor.execute(*i2uc, 0x1044u), "vi2uc executes");
    expect(vfpu.bits(0) == 0xFE0100FFu, "vi2uc packs four bytes");

    // vwbn keeps the value when the requested exponent is the current one.
    vfpu.set_s(0, 1.0f);
    const auto wbn = decode_vfpu((0x34u << 26) | (24u << 21) | (0x7Fu << 16));
    expect(wbn.has_value() && wbn->opcode == VfpuOpcode::Vwbn, "vwbn decodes");
    expect(wbn->immediate == 0x7F, "vwbn reads the whole exponent byte");
    expect(executor.execute(*wbn, 0x1048u), "vwbn executes");
    expect(vfpu.s(0) == 1.0f, "vwbn with the same exponent is a no-op");

    // A different exponent is written into the result.
    const auto wbn2 = decode_vfpu((0x34u << 26) | (24u << 21) | (0x80u << 16));
    expect(wbn2.has_value(), "vwbn decodes a second exponent");
    expect(executor.execute(*wbn2, 0x104Cu), "vwbn executes a rescale");
    expect((vfpu.bits(0) & 0x7F800000u) == 0x40000000u, "vwbn writes the requested exponent");

    // Every instruction in this group now executes, prefixed vrot included, so
    // nothing is allowed to fall through to the unimplemented path.
    expect(executor.unimplemented_count() == unimplemented_before,
           "the new operations are modelled, including prefixed vrot");

    if (failures != 0) {
        std::cerr << failures << " checks failed\n";
        return 1;
    }
    std::cout << "vr psp vfpu tests passed\n";
    return 0;
}
