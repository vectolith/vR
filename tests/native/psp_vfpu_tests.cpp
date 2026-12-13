#include "cpu/psp_vfpu_decode.h"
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
    memory.write_u32(0x08800000u, 0x3F800000u);
    memory.write_u32(0x08800004u, 0x40000000u);
    memory.write_u32(0x08800008u, 0x40400000u);
    memory.write_u32(0x0880000Cu, 0x40800000u);
    expect(executor.execute(*lvq, 0x1014u, 0x087FFFF0u, &memory), "lv.q executes");
    expect(vfpu.s(0) == 1.0f && vfpu.s(1) == 2.0f && vfpu.s(2) == 3.0f && vfpu.s(3) == 4.0f, "lv.q lane values");

    // vrcp.p S000, S100.
    const std::uint32_t rcp_word = (0x34u << 26) | (10u << 16) | (1u << 15) | (1u << 7);
    const auto rcp = decode_vfpu(rcp_word);
    expect(rcp.has_value() && rcp->opcode == VfpuOpcode::VRcp, "vrcp decodes");
    vfpu.set_s(10, 4.0f);
    vfpu.set_s(11, 2.0f);
    expect(vfpu_lane_index(rcp->vt, 0) == 10, "single-source operand uses a five-bit field");
    expect(executor.execute(*rcp, 0x1018u), "vrcp executes");
    expect(vfpu.s(0) == 0.25f && vfpu.s(1) == 0.5f, "vrcp lanes");

    // An operation the interpreter does not model is counted, not silently wrong.
    const std::uint32_t vwbn_word = (0x34u << 26) | (24u << 21);
    const auto wbn = decode_vfpu(vwbn_word);
    expect(wbn.has_value() && wbn->opcode == VfpuOpcode::Vwbn, "vwbn decodes");
    expect(!executor.execute(*wbn, 0x101Cu), "vwbn is not modelled");
    expect(executor.unimplemented_count() >= 1, "unimplemented operations are recorded");
    expect(executor.unimplemented().front().rfind("vwbn@", 0) == 0, "the recorded name is the opcode");

    if (failures != 0) {
        std::cerr << failures << " checks failed\n";
        return 1;
    }
    std::cout << "vr psp vfpu tests passed\n";
    return 0;
}
