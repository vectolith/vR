#include "mips_cpu.h"

#include <algorithm>
#include <array>
#include <bit>
#include <limits>

#include "psp_kernel.h"

namespace vr::psp {
namespace {
constexpr std::uint32_t kRegisterMask = 0x1Fu;
constexpr std::uint32_t kOpcodeShift = 26u;
constexpr std::uint32_t kRsShift = 21u;
constexpr std::uint32_t kRtShift = 16u;
constexpr std::uint32_t kRdShift = 11u;
constexpr std::uint32_t kShamtShift = 6u;

std::int32_t sign_extend_16(std::uint32_t value) {
    return static_cast<std::int32_t>(std::bit_cast<std::int16_t>(static_cast<std::uint16_t>(value)));
}

std::uint32_t arithmetic_shift_right(std::uint32_t value, std::uint32_t amount) {
    amount &= 0x1Fu;
    if (amount == 0u) return value;
    const auto shifted = value >> amount;
    return (value & 0x80000000u) != 0u
        ? shifted | (0xFFFFFFFFu << (32u - amount))
        : shifted;
}

bool add_overflow(std::int32_t a, std::int32_t b, std::int32_t& result) {
    const auto wide = static_cast<std::int64_t>(a) + static_cast<std::int64_t>(b);
    if (wide > std::numeric_limits<std::int32_t>::max() ||
        wide < std::numeric_limits<std::int32_t>::min()) {
        return true;
    }
    result = static_cast<std::int32_t>(wide);
    return false;
}

bool sub_overflow(std::int32_t a, std::int32_t b, std::int32_t& result) {
    const auto wide = static_cast<std::int64_t>(a) - static_cast<std::int64_t>(b);
    if (wide > std::numeric_limits<std::int32_t>::max() ||
        wide < std::numeric_limits<std::int32_t>::min()) {
        return true;
    }
    result = static_cast<std::int32_t>(wide);
    return false;
}
} // namespace

MipsCpu::MipsCpu(std::size_t memory_size) : memory_(memory_size, 0) {
    reset();
}

MipsCpu::MipsCpu(PspMemory& memory) : bus_(&memory) {
    reset();
}

void MipsCpu::reset(std::uint32_t entry_point) {
    for (auto& value : registers_) value = 0;
    pc_ = entry_point;
    next_pc_ = entry_point + 4u;
    hi_ = 0;
    lo_ = 0;
    fault_ = CpuFault::None;
    in_delay_slot_ = false;
    branch_scheduled_ = false;
        cop0_.reset();
        vfpu_.reset();
        vfpu_exec_.reset();
}

bool MipsCpu::load_words(std::uint32_t address, const std::vector<std::uint32_t>& words) {
    if ((address & 3u) != 0u || !valid_range(address, words.size() * sizeof(std::uint32_t))) {
        return false;
    }
    for (std::size_t i = 0; i < words.size(); ++i) {
        if (!write_u32(address + static_cast<std::uint32_t>(i * 4u), words[i])) return false;
    }
    return true;
}

std::uint32_t MipsCpu::reg(std::uint32_t index) const {
    return index == 0u || index >= 32u ? 0u : registers_[index];
}

void MipsCpu::set_reg(std::uint32_t index, std::uint32_t value) {
    if (index > 0u && index < 32u) registers_[index] = value;
}

bool MipsCpu::valid_range(std::uint32_t address, std::size_t width) const {
    if (bus_ != nullptr) return bus_->contains(address, width);
    const auto start = static_cast<std::size_t>(address);
    return start <= memory_.size() && width <= memory_.size() - start;
}

bool MipsCpu::read_u8(std::uint32_t address, std::uint8_t& value) const {
    if (bus_ != nullptr) return bus_->read_u8(address, value);
    if (!valid_range(address, 1)) return false;
    value = memory_[address];
    return true;
}

bool MipsCpu::read_u16(std::uint32_t address, std::uint16_t& value) const {
    if (bus_ != nullptr) return bus_->read_u16(address, value);
    if ((address & 1u) != 0u || !valid_range(address, 2)) return false;
    value = static_cast<std::uint16_t>(memory_[address]) |
            static_cast<std::uint16_t>(static_cast<std::uint16_t>(memory_[address + 1u]) << 8u);
    return true;
}

bool MipsCpu::read_u32(std::uint32_t address, std::uint32_t& value) const {
    if (bus_ != nullptr) {
        if (bus_->read_u32(address, value)) return true;
        return kernel_ != nullptr && kernel_->read_mmio(address, value);
    }
    if ((address & 3u) != 0u || !valid_range(address, 4)) return false;
    value = static_cast<std::uint32_t>(memory_[address]) |
            (static_cast<std::uint32_t>(memory_[address + 1u]) << 8u) |
            (static_cast<std::uint32_t>(memory_[address + 2u]) << 16u) |
            (static_cast<std::uint32_t>(memory_[address + 3u]) << 24u);
    return true;
}

bool MipsCpu::write_u8(std::uint32_t address, std::uint8_t value) {
    if (bus_ != nullptr) return bus_->write_u8(address, value);
    if (!valid_range(address, 1)) return false;
    memory_[address] = value;
    return true;
}

bool MipsCpu::write_u16(std::uint32_t address, std::uint16_t value) {
    if (bus_ != nullptr) return bus_->write_u16(address, value);
    if ((address & 1u) != 0u || !valid_range(address, 2)) return false;
    memory_[address] = static_cast<std::uint8_t>(value & 0xFFu);
    memory_[address + 1u] = static_cast<std::uint8_t>((value >> 8u) & 0xFFu);
    return true;
}

bool MipsCpu::write_u32(std::uint32_t address, std::uint32_t value) {
    if (bus_ != nullptr) {
        if (bus_->write_u32(address, value)) return true;
        return kernel_ != nullptr && kernel_->write_mmio(address, value);
    }
    if ((address & 3u) != 0u || !valid_range(address, 4)) return false;
    for (std::uint32_t i = 0; i < 4u; ++i) {
        memory_[address + i] = static_cast<std::uint8_t>((value >> (i * 8u)) & 0xFFu);
    }
    return true;
}

bool MipsCpu::fetch(std::uint32_t address, std::uint32_t& instruction) const {
    return read_u32(address, instruction);
}

bool MipsCpu::service_guest_calls() {
    if (kernel_ == nullptr) return false;

    // A handler returns through the sentinel: restore what the call interrupted.
    if (pc_ == kGuestCallReturn) {
        CallFrame frame{};
        if (!kernel_->pop_call_frame(frame)) {
            fault_ = CpuFault::InstructionOutOfRange;
            return true;
        }
        for (std::uint32_t index = 0; index < 32u; ++index) registers_[index] = frame.gpr[index];
        pc_ = frame.pc;
        next_pc_ = frame.next_pc;
        in_delay_slot_ = false;
        branch_scheduled_ = false;
        return true;
    }

    // A call may only start on a real instruction boundary: a pending branch delay
    // slot belongs to the code that was interrupted.
    if (in_delay_slot_ || !kernel_->has_pending_call()) return false;
    GuestCall call{};
    if (!kernel_->pop_pending_call(call)) return false;

    std::array<std::uint32_t, 32> gpr{};
    for (std::uint32_t index = 0; index < 32u; ++index) gpr[index] = registers_[index];
    kernel_->push_call_frame(gpr, pc_, next_pc_);

    registers_[4] = call.a0;
    registers_[5] = call.a1;
    registers_[6] = call.a2;
    registers_[31] = kGuestCallReturn;
    pc_ = call.function;
    next_pc_ = call.function + 4u;
    branch_scheduled_ = false;
    return true;
}

void MipsCpu::branch_to(std::uint32_t target, bool executing_delay_slot) {
    if (executing_delay_slot) {
        fault_ = CpuFault::ControlTransferInDelaySlot;
        return;
    }
    next_pc_ = target;
    branch_scheduled_ = true;
}

CpuFault MipsCpu::step() {
    if (fault_ != CpuFault::None) return fault_;

    // A queued callback or alarm handler is entered before the next fetch, so it runs
    // between instructions and never in the middle of a branch delay slot.
    if (kernel_ != nullptr && service_guest_calls()) return CpuFault::None;

    // Interrupts are sampled at the instruction boundary, before the next fetch.
    if (kernel_ != nullptr && cop0_.interrupts_enabled()) {
        const std::uint32_t vector = cop0_.raise(ExceptionCode::Interrupt, pc_, in_delay_slot_);
        cop0_.set_pending_mask(0);
        pc_ = vector;
        next_pc_ = vector + 4u;
        in_delay_slot_ = false;
        branch_scheduled_ = false;
        return CpuFault::None;
    }

    const std::uint32_t current_pc = pc_;
    if ((current_pc & 3u) != 0u) {
        fault_ = CpuFault::MisalignedInstruction;
        return fault_;
    }

    std::uint32_t instruction = 0;
    if (!fetch(current_pc, instruction)) {
        fault_ = CpuFault::InstructionOutOfRange;
        return fault_;
    }

    const bool executing_delay_slot = in_delay_slot_;
    pc_ = next_pc_;
    next_pc_ += 4u;
    branch_scheduled_ = false;
    in_delay_slot_ = false;

    const std::uint32_t opcode = instruction >> kOpcodeShift;
    const std::uint32_t rs = (instruction >> kRsShift) & kRegisterMask;
    const std::uint32_t rt = (instruction >> kRtShift) & kRegisterMask;
    const std::uint32_t rd = (instruction >> kRdShift) & kRegisterMask;
    const std::uint32_t shamt = (instruction >> kShamtShift) & kRegisterMask;
    const std::uint32_t funct = instruction & 0x3Fu;
    const std::uint32_t immediate = instruction & 0xFFFFu;
    const std::int32_t signed_immediate = sign_extend_16(immediate);
    const std::uint32_t lhs = reg(rs);
    const std::uint32_t rhs = reg(rt);
    std::uint32_t address = 0;
    std::uint32_t word = 0;
    std::uint16_t half = 0;
    std::uint8_t byte = 0;

    switch (opcode) {
    case 0x00: // SPECIAL
        switch (funct) {
        case 0x00: set_reg(rd, rhs << shamt); break; // SLL
        case 0x02: set_reg(rd, rhs >> shamt); break; // SRL
        case 0x03: set_reg(rd, arithmetic_shift_right(rhs, shamt)); break; // SRA
        case 0x04: set_reg(rd, rhs << (lhs & 0x1Fu)); break; // SLLV
        case 0x06: set_reg(rd, rhs >> (lhs & 0x1Fu)); break; // SRLV
        case 0x07: set_reg(rd, arithmetic_shift_right(rhs, lhs & 0x1Fu)); break; // SRAV
        case 0x08: branch_to(lhs, executing_delay_slot); break; // JR
        case 0x09: set_reg(rd, current_pc + 8u); branch_to(lhs, executing_delay_slot); break; // JALR
        case 0x0A: if (rhs == 0u) set_reg(rd, lhs); break; // MOVZ
        case 0x0B: if (rhs != 0u) set_reg(rd, lhs); break; // MOVN
        case 0x10: set_reg(rd, hi_); break; // MFHI
        case 0x11: hi_ = lhs; break; // MTHI
        case 0x12: set_reg(rd, lo_); break; // MFLO
        case 0x13: lo_ = lhs; break; // MTLO
        case 0x18: { // MULT
            const auto product = static_cast<std::int64_t>(std::bit_cast<std::int32_t>(lhs)) *
                                 static_cast<std::int64_t>(std::bit_cast<std::int32_t>(rhs));
            const auto bits = std::bit_cast<std::uint64_t>(product);
            lo_ = static_cast<std::uint32_t>(bits);
            hi_ = static_cast<std::uint32_t>(bits >> 32u);
            break;
        }
        case 0x19: { // MULTU
            const auto product = static_cast<std::uint64_t>(lhs) * static_cast<std::uint64_t>(rhs);
            lo_ = static_cast<std::uint32_t>(product);
            hi_ = static_cast<std::uint32_t>(product >> 32u);
            break;
        }
        case 0x1A: { // DIV; result is architecturally undefined for zero divisor and INT_MIN / -1
            const auto dividend = std::bit_cast<std::int32_t>(lhs);
            const auto divisor = std::bit_cast<std::int32_t>(rhs);
            if (divisor != 0 && !(dividend == std::numeric_limits<std::int32_t>::min() && divisor == -1)) {
                lo_ = static_cast<std::uint32_t>(dividend / divisor);
                hi_ = static_cast<std::uint32_t>(dividend % divisor);
            }
            break;
        }
        case 0x1B: // DIVU; result is architecturally undefined for zero divisor
            if (rhs != 0u) {
                lo_ = lhs / rhs;
                hi_ = lhs % rhs;
            }
            break;
        case 0x20: { // ADD
            std::int32_t result = 0;
            if (add_overflow(std::bit_cast<std::int32_t>(lhs), std::bit_cast<std::int32_t>(rhs), result)) fault_ = CpuFault::ArithmeticOverflow;
            else set_reg(rd, static_cast<std::uint32_t>(result));
            break;
        }
        case 0x21: set_reg(rd, lhs + rhs); break; // ADDU
        case 0x22: { // SUB
            std::int32_t result = 0;
            if (sub_overflow(std::bit_cast<std::int32_t>(lhs), std::bit_cast<std::int32_t>(rhs), result)) fault_ = CpuFault::ArithmeticOverflow;
            else set_reg(rd, static_cast<std::uint32_t>(result));
            break;
        }
        case 0x23: set_reg(rd, lhs - rhs); break; // SUBU
        case 0x24: set_reg(rd, lhs & rhs); break; // AND
        case 0x25: set_reg(rd, lhs | rhs); break; // OR
        case 0x26: set_reg(rd, lhs ^ rhs); break; // XOR
        case 0x27: set_reg(rd, ~(lhs | rhs)); break; // NOR
        case 0x2A: set_reg(rd, std::bit_cast<std::int32_t>(lhs) < std::bit_cast<std::int32_t>(rhs) ? 1u : 0u); break; // SLT
        case 0x2B: set_reg(rd, lhs < rhs ? 1u : 0u); break; // SLTU
        case 0x0C: { // SYSCALL: dispatched into the HLE service table
            if (kernel_ == nullptr) { fault_ = CpuFault::NoKernelAttached; break; }
            // The HLE call may block, wake or preempt threads, so the running
            // context is stored first. pc_ already points past the syscall and is
            // the address the thread resumes at.
            ThreadContext outgoing{};
            std::copy(std::begin(registers_), std::end(registers_), outgoing.gpr.begin());
            outgoing.pc = pc_;
            outgoing.hi = hi_;
            outgoing.lo = lo_;
            outgoing.vfpu_registers = vfpu_.registers();
            outgoing.vfpu_control = vfpu_.control_array();
            outgoing.vfpu_condition = vfpu_.condition();
            outgoing.source_prefix = vfpu_exec_.source_prefix();
            outgoing.dest_prefix = vfpu_exec_.dest_prefix();
            outgoing.source_prefix_active = vfpu_exec_.has_source_prefix();
            outgoing.dest_prefix_active = vfpu_exec_.has_dest_prefix();
            const std::uint32_t generation = kernel_->context_generation();
            kernel_->store_current_context(outgoing);

            const std::array<std::uint32_t, 4> arguments{reg(4u), reg(5u), reg(6u), reg(7u)};
            const HleResult result = kernel_->syscall(reg(2u), arguments);

            if (kernel_->context_generation() != generation) {
                const Thread* resumed = kernel_->current_thread();
                if (resumed != nullptr) {
                    std::copy(resumed->context.gpr.begin(), resumed->context.gpr.end(), std::begin(registers_));
                    pc_ = resumed->context.pc;
                    next_pc_ = pc_ + 4u;
                    hi_ = resumed->context.hi;
                    lo_ = resumed->context.lo;
                    vfpu_.set_registers(resumed->context.vfpu_registers);
                    vfpu_.set_control_array(resumed->context.vfpu_control);
                    vfpu_.set_condition(resumed->context.vfpu_condition);
                    vfpu_exec_.restore_prefixes(resumed->context.source_prefix,
                                                resumed->context.dest_prefix,
                                                resumed->context.source_prefix_active,
                                                resumed->context.dest_prefix_active);
                    branch_scheduled_ = false;
                    in_delay_slot_ = false;
                } else {
                    // Every thread is blocked or dead: park on the syscall result.
                    set_reg(2u, static_cast<std::uint32_t>(result.value));
                }
            } else {
                set_reg(2u, static_cast<std::uint32_t>(result.value));
            }
            break;
        }
        case 0x0D: { // BREAK: raises the breakpoint exception
            const std::uint32_t vector = cop0_.raise(ExceptionCode::Breakpoint, current_pc, executing_delay_slot);
            pc_ = vector;
            next_pc_ = vector + 4u;
            in_delay_slot_ = false;
            branch_scheduled_ = false;
            break;
        }
        default: fault_ = CpuFault::ReservedInstruction; break;
        }
        break;
    case 0x01: { // REGIMM
        const auto target = pc_ + (static_cast<std::uint32_t>(signed_immediate) << 2u);
        const auto signed_lhs = std::bit_cast<std::int32_t>(lhs);
        bool taken = false;
        bool link = false;
        switch (rt) {
        case 0x00: taken = signed_lhs < 0; break; // BLTZ
        case 0x01: taken = signed_lhs >= 0; break; // BGEZ
        case 0x10: taken = signed_lhs < 0; link = true; break; // BLTZAL
        case 0x11: taken = signed_lhs >= 0; link = true; break; // BGEZAL
        default: fault_ = CpuFault::ReservedInstruction; break;
        }
        if (fault_ == CpuFault::None) {
            if (link) set_reg(31u, current_pc + 8u);
            branch_to(taken ? target : next_pc_, executing_delay_slot);
        }
        break;
    }
    case 0x02: // J
    case 0x03: { // JAL
        const std::uint32_t target = ((current_pc + 4u) & 0xF0000000u) | ((instruction & 0x03FFFFFFu) << 2u);
        if (opcode == 0x03) set_reg(31u, current_pc + 8u);
        branch_to(target, executing_delay_slot);
        break;
    }
    case 0x04: // BEQ
        branch_to(lhs == rhs ? pc_ + (static_cast<std::uint32_t>(signed_immediate) << 2u) : next_pc_, executing_delay_slot);
        break;
    case 0x05: // BNE
        branch_to(lhs != rhs ? pc_ + (static_cast<std::uint32_t>(signed_immediate) << 2u) : next_pc_, executing_delay_slot);
        break;
    case 0x06: // BLEZ
        branch_to(std::bit_cast<std::int32_t>(lhs) <= 0 ? pc_ + (static_cast<std::uint32_t>(signed_immediate) << 2u) : next_pc_, executing_delay_slot);
        break;
    case 0x07: // BGTZ
        branch_to(std::bit_cast<std::int32_t>(lhs) > 0 ? pc_ + (static_cast<std::uint32_t>(signed_immediate) << 2u) : next_pc_, executing_delay_slot);
        break;
    case 0x08: { // ADDI
        std::int32_t result = 0;
        if (add_overflow(std::bit_cast<std::int32_t>(lhs), signed_immediate, result)) fault_ = CpuFault::ArithmeticOverflow;
        else set_reg(rt, static_cast<std::uint32_t>(result));
        break;
    }
    case 0x09: set_reg(rt, lhs + static_cast<std::uint32_t>(signed_immediate)); break; // ADDIU
    case 0x0A: set_reg(rt, std::bit_cast<std::int32_t>(lhs) < signed_immediate ? 1u : 0u); break; // SLTI
    case 0x0B: set_reg(rt, lhs < static_cast<std::uint32_t>(signed_immediate) ? 1u : 0u); break; // SLTIU
    case 0x0C: set_reg(rt, lhs & immediate); break; // ANDI
    case 0x0D: set_reg(rt, lhs | immediate); break; // ORI
    case 0x0E: set_reg(rt, lhs ^ immediate); break; // XORI
    case 0x0F: set_reg(rt, immediate << 16u); break; // LUI
    case 0x20: // LB
    case 0x24: // LBU
        address = lhs + static_cast<std::uint32_t>(signed_immediate);
        if (!read_u8(address, byte)) fault_ = CpuFault::DataOutOfRange;
        else set_reg(rt, opcode == 0x20 ? static_cast<std::uint32_t>(static_cast<std::int32_t>(std::bit_cast<std::int8_t>(byte))) : byte);
        break;
    case 0x21: // LH
    case 0x25: // LHU
        address = lhs + static_cast<std::uint32_t>(signed_immediate);
        if ((address & 1u) != 0u) fault_ = CpuFault::MisalignedData;
        else if (!read_u16(address, half)) fault_ = CpuFault::DataOutOfRange;
        else set_reg(rt, opcode == 0x21 ? static_cast<std::uint32_t>(static_cast<std::int32_t>(std::bit_cast<std::int16_t>(half))) : half);
        break;
    case 0x23: // LW
        address = lhs + static_cast<std::uint32_t>(signed_immediate);
        if ((address & 3u) != 0u) fault_ = CpuFault::MisalignedData;
        else if (!read_u32(address, word)) fault_ = CpuFault::DataOutOfRange;
        else set_reg(rt, word);
        break;
    case 0x28: // SB
        address = lhs + static_cast<std::uint32_t>(signed_immediate);
        if (!write_u8(address, static_cast<std::uint8_t>(rhs))) fault_ = CpuFault::DataOutOfRange;
        break;
    case 0x29: // SH
        address = lhs + static_cast<std::uint32_t>(signed_immediate);
        if ((address & 1u) != 0u) fault_ = CpuFault::MisalignedData;
        else if (!write_u16(address, static_cast<std::uint16_t>(rhs))) fault_ = CpuFault::DataOutOfRange;
        break;
    case 0x2B: // SW
        address = lhs + static_cast<std::uint32_t>(signed_immediate);
        if ((address & 3u) != 0u) fault_ = CpuFault::MisalignedData;
        else if (!write_u32(address, rhs)) fault_ = CpuFault::DataOutOfRange;
        break;
    case 0x10: { // COP0: MFC0, MTC0, ERET
        if (rs == 0x00u) set_reg(rt, cop0_.read(rd));
        else if (rs == 0x04u) cop0_.write(rd, rhs);
        else if (rs == 0x10u && funct == 0x18u) { // ERET
            pc_ = cop0_.return_from_exception();
            next_pc_ = pc_ + 4u;
            in_delay_slot_ = false;
            branch_scheduled_ = false;
        } else {
            fault_ = CpuFault::ReservedInstruction;
        }
        break;
    }
    case 0x12: { // COP2: VFPU register transfers
        switch (rs) {
        case 0x00: set_reg(rt, vfpu_.bits(static_cast<int>(rd))); break;    // MFC2
        case 0x04: vfpu_.set_bits(static_cast<int>(rd), rhs); break;        // MTC2
        case 0x02: set_reg(rt, vfpu_.control(static_cast<int>(rd))); break; // CFC2
        case 0x06: vfpu_.set_control(static_cast<int>(rd), rhs); break;     // CTC2
        default: fault_ = CpuFault::UnsupportedCoprocessor; break;
        }
        break;
    }
    default: {
        // The VFPU group (0x18, 0x19, 0x1B, 0x32, 0x34, 0x36, 0x37, 0x3A, 0x3C,
        // 0x3E, 0x3F) is decoded from the word rather than a switch table.
        if (const auto vfpu_op = decode_vfpu(instruction); vfpu_op.has_value()) {
            vfpu_exec_.execute(*vfpu_op, current_pc, reg(vfpu_op->gpr_base), bus_);
            break;
        }
        fault_ = CpuFault::ReservedInstruction;
        break;
    }
    }

    registers_[0] = 0;
    if (fault_ != CpuFault::None) {
        pc_ = current_pc;
        next_pc_ = current_pc + 4u;
        in_delay_slot_ = false;
        return fault_;
    }

    in_delay_slot_ = branch_scheduled_;
    cop0_.advance_count(1u);
    return CpuFault::None;
}

} // namespace vr::psp
