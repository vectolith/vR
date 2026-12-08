#include "psp_ge.h"

#include <algorithm>
#include <cmath>

#include "../memory/psp_memory.h"

namespace vr::psp {
namespace {

// PRIM packs the primitive type in bits 16-18 and the vertex count in the low
// 16 bits.
constexpr std::uint32_t kPrimTypeShift = 16;
constexpr std::uint32_t kPrimTypeMask = 0x7u;
constexpr std::uint32_t kPrimCountMask = 0xFFFFu;

// Commands that only feed the transform/lighting unit that this backend does
// not implement. They are accepted and ignored so a display list keeps running;
// anything else outside the supported subset stops the list.
[[nodiscard]] bool is_transform_state(std::uint8_t command) noexcept {
    return (command >= 0x2Au && command <= 0x4Du) || (command >= 0x52u && command <= 0x9Au) ||
           (command >= 0xF0u && command <= 0xF9u);
}

} // namespace

const char* to_string(GeListStatus status) noexcept {
    switch (status) {
    case GeListStatus::Completed: return "completed";
    case GeListStatus::Finished: return "finished";
    case GeListStatus::UnsupportedCommand: return "unsupported-command";
    case GeListStatus::UnsupportedVertexLayout: return "unsupported-vertex-layout";
    case GeListStatus::InvalidAddress: return "invalid-address";
    case GeListStatus::CallStackOverflow: return "call-stack-overflow";
    case GeListStatus::BudgetExhausted: return "budget-exhausted";
    default: return "unknown";
    }
}

GeContext::GeContext(PspMemory& memory, GeRasterTarget& target)
    : memory_(memory), target_(memory, memory, state_), rasterizer_(state_, memory, target) {}

GeRasterVertex GeContext::to_raster(const GeVertex& vertex) const noexcept {
    GeRasterVertex out;
    out.x = vertex.position[0] + static_cast<float>(state_.offset_x) / 16.0f;
    out.y = vertex.position[1] + static_cast<float>(state_.offset_y) / 16.0f;

    const float z = vertex.position[2];
    const float z16 = (z >= -1.0f && z <= 1.0f) ? z * 65535.0f : z;
    out.z = std::clamp(z16 / 65535.0f, 0.0f, 1.0f);

    out.u = vertex.texture[0];
    out.v = vertex.texture[1];
    out.color = vertex.color;
    out.inv_w = 1.0f;
    return out;
}

void GeContext::draw_primitive(std::uint32_t type, std::uint32_t count, GeListResult& result) {
    if (count == 0) return;

    const std::size_t words_per_vertex = ge_vertex_word_count(state_.vertex_type);
    if (words_per_vertex == 0) {
        result.status = GeListStatus::UnsupportedVertexLayout;
        return;
    }

    std::vector<GeVertex> vertices;
    vertices.reserve(count);

    std::uint32_t address = vertex_address_;
    for (std::uint32_t i = 0; i < count; ++i) {
        scratch_.assign(words_per_vertex, 0);
        for (std::size_t word = 0; word < words_per_vertex; ++word) {
            std::uint32_t value = 0;
            if (!memory_.read_u32(address + static_cast<std::uint32_t>(word * 4), value)) {
                result.status = GeListStatus::InvalidAddress;
                return;
            }
            scratch_[word] = value;
        }
        address += static_cast<std::uint32_t>(words_per_vertex * 4);

        GeVertex vertex;
        if (ge_decode_vertex(state_.vertex_type, scratch_.data(), scratch_.size(), vertex) !=
            GeVertexLayout::Supported) {
            result.status = GeListStatus::UnsupportedVertexLayout;
            return;
        }
        vertices.push_back(vertex);
    }

    vertex_address_ = address;
    ++result.draw_calls;
    result.vertices += count;

    std::vector<GeRasterVertex> raster;
    raster.reserve(vertices.size());
    for (const auto& vertex : vertices) raster.push_back(to_raster(vertex));

    auto& backend = rasterizer_;
    const std::size_t available = raster.size();

    switch (type) {
    case 0: // points
        for (std::size_t i = 0; i < available; ++i) backend.draw_point(raster[i]);
        break;
    case 1: // lines
        for (std::size_t i = 0; i + 1 < available; i += 2) backend.draw_line(raster[i], raster[i + 1]);
        break;
    case 2: // line strip
        for (std::size_t i = 0; i + 1 < available; ++i) backend.draw_line(raster[i], raster[i + 1]);
        break;
    case 3: // triangles
        for (std::size_t i = 0; i + 2 < available; i += 3) {
            backend.draw_triangle(raster[i], raster[i + 1], raster[i + 2]);
        }
        break;
    case 4: // triangle strip
        for (std::size_t i = 0; i + 2 < available; ++i) {
            if ((i & 1u) == 0u) {
                backend.draw_triangle(raster[i], raster[i + 1], raster[i + 2]);
            } else {
                backend.draw_triangle(raster[i + 1], raster[i], raster[i + 2]);
            }
        }
        break;
    case 5: // triangle fan
        for (std::size_t i = 1; i + 1 < available; ++i) {
            backend.draw_triangle(raster[0], raster[i], raster[i + 1]);
        }
        break;
    case 6: // sprites, two vertices per quad
        for (std::size_t i = 0; i + 1 < available; i += 2) {
            backend.draw_sprite(raster[i], raster[i + 1]);
        }
        break;
    default:
        result.status = GeListStatus::UnsupportedCommand;
        result.stop_command = type;
        break;
    }
}

GeListResult GeContext::run(std::uint32_t list_address, std::uint32_t max_commands) {
    GeListResult result{};
    std::vector<std::uint32_t> call_stack;
    std::uint32_t pc = list_address;

    while (result.commands < max_commands) {
        std::uint32_t word = 0;
        if (!memory_.read_u32(pc, word)) {
            result.status = GeListStatus::InvalidAddress;
            result.stop_address = pc;
            return result;
        }

        ++result.commands;
        const auto command = static_cast<GeCommand>(static_cast<std::uint8_t>(word >> 24));
        const std::uint32_t argument = word & 0xFFFFFFu;
        std::uint32_t next_pc = pc + 4u;

        switch (command) {
        case GeCommand::Nop:
        case GeCommand::NopFF:
            break;
        case GeCommand::Finish:
            result.status = GeListStatus::Finished;
            result.stop_address = pc;
            return result;
        case GeCommand::End:
            result.status = GeListStatus::Completed;
            result.stop_address = pc;
            return result;
        case GeCommand::Vaddr:
            // VADDR carries a 24-bit offset into main memory; resolve it
            // against RAM first, then VRAM.
            vertex_address_ = memory_.contains(PspMemory::kRamBase + argument, 4)
                                  ? PspMemory::kRamBase + argument
                                  : PspMemory::kVramBase + argument;
            break;
        case GeCommand::Prim:
            draw_primitive((argument >> kPrimTypeShift) & kPrimTypeMask,
                           argument & kPrimCountMask, result);
            if (result.status != GeListStatus::Completed) {
                result.stop_address = pc;
                return result;
            }
            break;
        case GeCommand::Jump:
            next_pc = argument;
            break;
        case GeCommand::Call:
            if (call_stack.size() >= kMaxCallStack) {
                result.status = GeListStatus::CallStackOverflow;
                result.stop_address = pc;
                return result;
            }
            call_stack.push_back(next_pc);
            next_pc = argument;
            break;
        case GeCommand::Ret:
            if (call_stack.empty()) {
                result.status = GeListStatus::InvalidAddress;
                result.stop_address = pc;
                return result;
            }
            next_pc = call_stack.back();
            call_stack.pop_back();
            break;
        case GeCommand::Signal:
            next_pc = pc + 12u; // command word plus two parameter words
            break;
        default:
            if (!state_.write_command(command, argument)) {
                const auto id = static_cast<std::uint8_t>(command);
                if (id >= 0x40u || is_transform_state(id)) {
                    ++result.unknown_registers;
                } else {
                    result.status = GeListStatus::UnsupportedCommand;
                    result.stop_command = id;
                    result.stop_address = pc;
                    return result;
                }
            }
            break;
        }

        pc = next_pc;
    }

    result.status = GeListStatus::BudgetExhausted;
    result.stop_address = pc;
    return result;
}

} // namespace vr::psp
