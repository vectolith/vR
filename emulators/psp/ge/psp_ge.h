#pragma once

#include <cstdint>
#include <vector>

#include "psp_ge_raster.h"
#include "psp_ge_registers.h"
#include "psp_ge_target.h"
#include "psp_ge_vertex.h"

namespace vr::psp {

class PspMemory;

enum class GeListStatus : std::uint8_t {
    Completed,                // END (0x0C)
    Finished,                 // FINISH (0x0F)
    UnsupportedCommand,       // a command outside this backend's subset
        UnsupportedVertexLayout,  // VTYPE has no position or an unusable layout
    InvalidAddress,           // list or vertex data left mapped memory
    CallStackOverflow,
    BudgetExhausted
};

[[nodiscard]] const char* to_string(GeListStatus status) noexcept;

struct GeListResult {
    GeListStatus status{GeListStatus::Completed};
    std::uint32_t commands{0};
    std::uint32_t draw_calls{0};
    std::uint32_t vertices{0};
    std::uint32_t unknown_registers{0};
    std::uint32_t stop_command{0xFFFFu};
    std::uint32_t stop_address{0};
};

// Owns GE state plus the software rasterizer backend and executes display
// lists. Vertices are read from memory at the address set by VADDR, exactly as
// the hardware does; they are expected in screen space (12.4 fixed point
// pixels), and z is either a 0..1 window depth or a raw 16-bit depth value.
class GeContext {
public:
    static constexpr std::size_t kMaxCallStack = 64;

    GeContext(PspMemory& memory, GeRasterTarget& target);

    [[nodiscard]] GeState& state() noexcept { return state_; }
    [[nodiscard]] const GeState& state() const noexcept { return state_; }
    [[nodiscard]] GeRasterizer& rasterizer() noexcept { return rasterizer_; }
    [[nodiscard]] const GeRasterizer& rasterizer() const noexcept { return rasterizer_; }
    [[nodiscard]] std::uint32_t vertex_address() const noexcept { return vertex_address_; }
    [[nodiscard]] std::uint32_t index_address() const noexcept { return index_address_; }

    GeListResult run(std::uint32_t list_address, std::uint32_t max_commands = 1u << 20);

private:
    [[nodiscard]] GeRasterVertex to_raster(const GeVertex& vertex) const noexcept;
    bool collect_vertices(std::uint32_t count, std::vector<GeVertex>& out, GeListResult& result);
    void emit_primitive(std::uint32_t type, const std::vector<GeVertex>& vertices, GeListResult& result);
    void draw_primitive(std::uint32_t type, std::uint32_t count, GeListResult& result);
    void draw_patches(bool spline, std::uint32_t argument, GeListResult& result);
    void run_transfer();

    PspMemory& memory_;
    GeState state_{};
    GeVramTarget target_;
    GeRasterizer rasterizer_;
    std::uint32_t vertex_address_{0};
    std::uint32_t index_address_{0};
    std::vector<std::uint32_t> scratch_;
    std::vector<std::uint8_t> vertex_scratch_;
};

} // namespace vr::psp
