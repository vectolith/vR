#include "psp_cop0.h"

namespace vr::psp {

void Cop0::reset() noexcept {
    status_ = 0;
    cause_ = 0;
    epc_ = 0;
    bad_vaddr_ = 0;
    count_ = 0;
    compare_ = 0;
    pending_ = 0;
    intc_enable_ = 0;
    exception_code_ = 0;
    exception_taken_ = false;
}

std::uint32_t Cop0::read(std::uint32_t index) const noexcept {
    switch (index) {
    case kCop0Status: return status_;
    case kCop0Cause: return cause_;
    case kCop0Epc: return epc_;
    case kCop0BadVAddr: return bad_vaddr_;
    case kCop0Count: return count_;
    case kCop0Compare: return compare_;
    case kCop0PrId: return 0x00000000u; // Allegrex PRId is read as zero by the kernel
    case kCop0Config: return 0x00000000u;
    default: return 0;
    }
}

void Cop0::write(std::uint32_t index, std::uint32_t value) noexcept {
    switch (index) {
    case kCop0Status: status_ = value; break;
    case kCop0Cause: cause_ = (cause_ & 0x0000FF00u) | (value & ~0x0000FF00u); break;
    case kCop0Epc: epc_ = value; break;
    case kCop0BadVAddr: bad_vaddr_ = value; break;
    case kCop0Count: count_ = value; break;
    case kCop0Compare: compare_ = value; break;
    default: break;
    }
}

bool Cop0::interrupts_enabled() const noexcept {
    if ((status_ & kStatusIe) == 0u || (status_ & kStatusExl) != 0u) return false;
    const std::uint32_t im = (status_ & kStatusImMask) >> 8u;
    const std::uint32_t low = pending_ & im;
    const std::uint32_t high = pending_ & intc_enable_ & ~0xFFu;
    return low != 0u || high != 0u;
}

bool Cop0::exception_pending() const noexcept {
    return exception_taken_;
}

std::uint32_t Cop0::raise(ExceptionCode code, std::uint32_t epc, bool in_delay_slot, std::uint32_t bad_address) noexcept {
    // EPC points at the faulting instruction; when the fault happened in a delay
    // slot the kernel expects the branch to be re-executed, which the Allegrex
    // signals through Cause.BD and by keeping EPC on the branch.
    epc_ = epc;
    if (bad_address != 0u) bad_vaddr_ = bad_address;
    cause_ = (cause_ & 0x0000FF00u) | (static_cast<std::uint32_t>(code) << 2u);
    if (in_delay_slot) cause_ |= 0x80000000u;
    else cause_ &= 0x7FFFFFFFu;
    status_ |= kStatusExl;
    exception_code_ = static_cast<std::uint32_t>(code);
    exception_taken_ = true;
    return kGeneralExceptionVector;
}

std::uint32_t Cop0::return_from_exception() noexcept {
    status_ &= ~kStatusExl;
    exception_taken_ = false;
    exception_code_ = 0;
    return epc_;
}

void Cop0::advance_count(std::uint32_t instructions) noexcept {
    count_ += instructions;
}

} // namespace vr::psp
