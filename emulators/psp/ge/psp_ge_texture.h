#pragma once

#include <cstdint>

#include "psp_ge_registers.h"

namespace vr::psp {

class PspMemory;

// Samples GE textures out of PSP memory. Only unswizzled linear layouts are
// supported; swizzled requests report unusable so callers can flag the draw
// instead of producing garbage.
class GeTextureSampler {
public:
    GeTextureSampler(const PspMemory& memory, const GeState& state);

    [[nodiscard]] bool usable() const noexcept;
    // u, v are normalised texture coordinates (1.0 spans the whole texture).
    [[nodiscard]] std::uint32_t sample(float u, float v) const noexcept;

private:
    [[nodiscard]] std::uint32_t texel(int x, int y) const noexcept;
    [[nodiscard]] std::uint32_t palette_entry(std::uint32_t index) const noexcept;
    [[nodiscard]] std::uint32_t resolve(std::uint32_t address) const noexcept;
    [[nodiscard]] int wrap(int value, int limit, std::uint32_t mode) const noexcept;

    const PspMemory& memory_;
    const GeState& state_;
};

} // namespace vr::psp
