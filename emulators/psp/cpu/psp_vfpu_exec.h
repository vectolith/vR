#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "psp_vfpu.h"
#include "psp_vfpu_decode.h"

#include "../memory/psp_memory.h"

namespace vr::psp {

// Executes decoded VFPU instructions against the VFPU register file.
//
// Operations the interpreter does not model yet are counted and named instead of
// silently producing wrong values, so a test can assert that a program only used
// the implemented subset.
class VfpuExecutor {
public:
    explicit VfpuExecutor(Vfpu& vfpu);

    void reset() noexcept;

    // Executes one instruction. Returns false when the operation is not modelled
    // yet, after recording its name.
    // gpr_base_value is GPR[instruction.gpr_base], read by the CPU before the call.
    bool execute(const VfpuInstruction& instruction, std::uint32_t program_counter,
                 std::uint32_t gpr_base_value = 0, PspMemory* memory = nullptr);

    void set_source_prefix(const VfpuSourcePrefix& prefix) noexcept { source_prefix_ = prefix; }
    void set_dest_prefix(const VfpuDestPrefix& prefix) noexcept { dest_prefix_ = prefix; }
    [[nodiscard]] bool has_source_prefix() const noexcept { return source_prefix_active_; }
    [[nodiscard]] bool has_dest_prefix() const noexcept { return dest_prefix_active_; }
        void clear_prefixes() noexcept;
        // Prefix state belongs to the running thread: a half-applied prefix must
        // not survive a context switch and land on another thread's instruction.
        [[nodiscard]] const VfpuSourcePrefix& source_prefix() const noexcept { return source_prefix_; }
        [[nodiscard]] const VfpuDestPrefix& dest_prefix() const noexcept { return dest_prefix_; }
        void restore_prefixes(const VfpuSourcePrefix& source, const VfpuDestPrefix& dest,
                              bool source_active, bool dest_active) noexcept;

    [[nodiscard]] const std::vector<std::string>& unimplemented() const noexcept { return unimplemented_; }
    [[nodiscard]] int unimplemented_count() const noexcept { return static_cast<int>(unimplemented_.size()); }

private:
    void note_unimplemented(const VfpuInstruction& instruction, std::uint32_t program_counter);
    [[nodiscard]] float read_lane(const VectorOperand& operand, std::uint8_t lane) const;
    [[nodiscard]] float read_raw_lane(const VectorOperand& operand, std::uint8_t lane) const;
    void write_lane(const VectorOperand& operand, std::uint8_t lane, float value);
    [[nodiscard]] bool lane_masked(std::uint8_t lane) const;
    [[nodiscard]] float apply_saturation(std::uint8_t lane, float value) const;
    [[nodiscard]] float table_constant(int index) const;
    [[nodiscard]] std::uint32_t next_random() noexcept;

    Vfpu& vfpu_;
    VfpuSourcePrefix source_prefix_{};
    VfpuDestPrefix dest_prefix_{};
    bool source_prefix_active_{false};
    bool dest_prefix_active_{false};
    std::uint32_t rng_state_{0x2545F491u};
    std::vector<std::string> unimplemented_;
};

} // namespace vr::psp
