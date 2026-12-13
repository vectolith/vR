#include "psp_ge.h"

#include <algorithm>
#include <cmath>
#include <cstring>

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
    return (command >= 0x52u && command <= 0x9Au) || (command >= 0xF0u && command <= 0xF9u);
}

[[nodiscard]] std::uint32_t resolve_vram(std::uint32_t address) noexcept {
    if (address >= PspMemory::kVramBase && address < PspMemory::kVramBase + PspMemory::kVramSize) {
        return address;
    }
    return PspMemory::kVramBase + (address & (PspMemory::kVramSize - 1u));
}

[[nodiscard]] std::size_t transfer_pixel_size(std::uint32_t width_code) noexcept {
    switch (width_code & 0x3u) {
    case 0: return 4u;
    case 1: return 3u;
    case 2: return 2u;
    default: return 1u;
    }
}

[[nodiscard]] float bezier_basis(int index, float t) noexcept {
    const float u = 1.0f - t;
    switch (index) {
    case 0: return u * u * u;
    case 1: return 3.0f * u * u * t;
    case 2: return 3.0f * u * t * t;
    default: return t * t * t;
    }
}

// Uniform cubic B-spline basis, the basis the GE spline patch uses when the
// knot spacing is even.
[[nodiscard]] float spline_basis(int index, float t) noexcept {
    const float t2 = t * t;
    const float t3 = t2 * t;
    switch (index) {
    case 0: return (-t3 + 3.0f * t2 - 3.0f * t + 1.0f) / 6.0f;
    case 1: return (3.0f * t3 - 6.0f * t2 + 4.0f) / 6.0f;
    case 2: return (-3.0f * t3 + 3.0f * t2 + 3.0f * t + 1.0f) / 6.0f;
    default: return t3 / 6.0f;
    }
}

// Evaluates one 4x4 control patch at (s, t) with a separable tensor-product
// basis, which is what both patch kinds are.
void evaluate_patch(bool spline, const float control[16][3], float s, float t,
                    float out[3]) noexcept {
    out[0] = 0.0f;
    out[1] = 0.0f;
    out[2] = 0.0f;
    for (int row = 0; row < 4; ++row) {
        const float wv = spline ? spline_basis(row, t) : bezier_basis(row, t);
        if (wv == 0.0f) continue;
        for (int column = 0; column < 4; ++column) {
            const float wu = spline ? spline_basis(column, s) : bezier_basis(column, s);
            if (wu == 0.0f) continue;
            const float weight = wu * wv;
            const float* point = control[row * 4 + column];
            out[0] += point[0] * weight;
            out[1] += point[1] * weight;
            out[2] += point[2] * weight;
        }
    }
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

    // Skinning happens before the world transform, exactly as the transform unit
    // does it: the weighted bone matrix maps the vertex into model space first.
    GeVertex effective = vertex;
    GeMatrix skin;
    if (!ge_vertex_is_through(state_.vertex_type) && vertex.weight_count > 0 &&
        state_.transform.skin_matrix(vertex.weights, vertex.weight_count, skin)) {
        float skinned[3]{0.0f, 0.0f, 0.0f};
        ge_matrix_apply(skin, vertex.position, skinned);
        for (int i = 0; i < 3; ++i) effective.position[i] = skinned[i];
        for (int column = 0; column < 3; ++column) {
            effective.normal[column] = vertex.normal[0] * skin.m[0][column] +
                                       vertex.normal[1] * skin.m[1][column] +
                                       vertex.normal[2] * skin.m[2][column];
        }
    }

    if (!ge_vertex_is_through(state_.vertex_type) && state_.transform.projection_loaded) {
        float screen[3]{0.0f, 0.0f, 0.0f};
        if (!ge_transform_project(state_.transform, effective.position, screen)) {
            out.discard = true;
        } else {
            out.x = screen[0];
            out.y = screen[1];
            out.z = std::clamp(screen[2], 0.0f, 1.0f);
        }
    } else {
        out.x = effective.position[0] + static_cast<float>(state_.offset_x) / 16.0f;
        out.y = effective.position[1] + static_cast<float>(state_.offset_y) / 16.0f;

        const float z = effective.position[2];
        const float z16 = (z >= -1.0f && z <= 1.0f) ? z * 65535.0f : z;
        out.z = std::clamp(z16 / 65535.0f, 0.0f, 1.0f);
    }

    out.u = effective.texture[0];
    out.v = effective.texture[1];
    out.color = effective.color;

    if (state_.lighting.enabled) {
        // Lighting happens in world space: the position through the world matrix,
        // the normal through its linear part.
        float world_position[3]{effective.position[0], effective.position[1], effective.position[2]};
        ge_matrix_apply(state_.transform.world, effective.position, world_position);
        const GeMatrix& world = state_.transform.world;
        float world_normal[3]{0.0f, 0.0f, 0.0f};
        for (int column = 0; column < 3; ++column) {
            world_normal[column] = effective.normal[0] * world.m[0][column] +
                                   effective.normal[1] * world.m[1][column] +
                                   effective.normal[2] * world.m[2][column];
        }
        float eye[3]{0.0f, 0.0f, 0.0f};
        ge_eye_position(state_.transform, eye);
        out.color = state_.lighting.shade(world_position, world_normal, eye);
    }
    out.inv_w = 1.0f;
    return out;
}

bool GeContext::collect_vertices(std::uint32_t count, std::vector<GeVertex>& out,
                                 GeListResult& result) {
    const GeVertexLayoutInfo layout = ge_vertex_layout(state_.vertex_type);
    if (!layout.supported || layout.stride == 0) {
        result.status = GeListStatus::UnsupportedVertexLayout;
        return false;
    }

    const std::uint32_t stride = static_cast<std::uint32_t>(layout.stride);
    out.clear();
    out.reserve(out.size() + count);

    const auto read_vertex = [&](std::uint32_t slot, GeVertex& vertex) -> bool {
        const std::uint32_t address = vertex_address_ + slot * stride;
        vertex_scratch_.assign(layout.stride, 0);
        for (std::size_t byte = 0; byte < layout.stride; ++byte) {
            std::uint8_t value = 0;
            if (!memory_.read_u8(address + static_cast<std::uint32_t>(byte), value)) return false;
            vertex_scratch_[byte] = value;
        }
        return ge_decode_vertex(layout, vertex_scratch_.data(), vertex_scratch_.size(),
                                state_.morph_weights, vertex) == GeVertexLayout::Supported;
    };

    const auto read_index = [&](std::uint32_t address, std::uint32_t width) -> std::uint32_t {
        std::uint32_t low = 0;
        std::uint32_t high = 0;
        const std::uint32_t aligned = address & ~3u;
        if (!memory_.read_u32(aligned, low)) return 0xFFFFFFFFu;
        const std::uint32_t shift = (address & 3u) * 8u;
        std::uint32_t value = low >> shift;
        if (shift != 0u && width == 2u) {
            if (!memory_.read_u32(aligned + 4u, high)) return 0xFFFFFFFFu;
            value |= high << (32u - shift);
        }
        return width == 1u ? (value & 0xFFu) : (value & 0xFFFFu);
    };

    const GeIndexType index_type = ge_index_type(state_.vertex_type);

    if (index_type == GeIndexType::None) {
        for (std::uint32_t i = 0; i < count; ++i) {
            GeVertex vertex;
            if (!read_vertex(i, vertex)) {
                result.status = GeListStatus::InvalidAddress;
                return false;
            }
            out.push_back(vertex);
        }
        vertex_address_ += count * stride;
    } else {
        const std::uint32_t width = index_type == GeIndexType::U8 ? 1u : 2u;
        std::uint32_t cursor = index_address_;
        for (std::uint32_t i = 0; i < count; ++i) {
            const std::uint32_t slot = read_index(cursor, width);
            cursor += width;
            if (slot == 0xFFFFFFFFu) {
                result.status = GeListStatus::InvalidAddress;
                return false;
            }
            GeVertex vertex;
            if (!read_vertex(slot, vertex)) {
                result.status = GeListStatus::InvalidAddress;
                return false;
            }
            out.push_back(vertex);
        }
        index_address_ = cursor;
    }
    return true;
}

void GeContext::emit_primitive(std::uint32_t type, const std::vector<GeVertex>& vertices,
                               GeListResult& result) {
    ++result.draw_calls;
    result.vertices += static_cast<std::uint32_t>(vertices.size());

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

void GeContext::draw_primitive(std::uint32_t type, std::uint32_t count, GeListResult& result) {
    if (count == 0) return;

    std::vector<GeVertex> vertices;
    if (!collect_vertices(count, vertices, result)) return;
    emit_primitive(type, vertices, result);
}

void GeContext::draw_patches(bool spline, std::uint32_t argument, GeListResult& result) {
    // BEZIER and SPLINE pack the patch counts in the low byte (u) and the next
    // byte (v); each patch consumes sixteen control vertices.
    const std::uint32_t u_patches = argument & 0xFFu;
    const std::uint32_t v_patches = (argument >> 8) & 0xFFu;
    const std::uint32_t patches = u_patches * v_patches;
    if (patches == 0) return;

    const GeVertexLayoutInfo layout = ge_vertex_layout(state_.vertex_type);
    if (!layout.supported || layout.stride == 0) {
        result.status = GeListStatus::UnsupportedVertexLayout;
        return;
    }

    std::vector<GeVertex> control;
    if (!collect_vertices(patches * 16u, control, result)) return;

    std::uint32_t u_div = state_.patch_division & 0xFFu;
    std::uint32_t v_div = (state_.patch_division >> 8) & 0xFFu;
    if (u_div == 0) u_div = 1;
    if (v_div == 0) v_div = 1;
    // A single command may not subdivide without bound; the hardware limit is 64
    // segments per axis.
    u_div = std::min(u_div, 64u);
    v_div = std::min(v_div, 64u);

    std::vector<GeVertex> tessellated;
    tessellated.reserve(static_cast<std::size_t>(patches) * (u_div + 1u) * (v_div + 1u) * 6u);

    for (std::uint32_t patch = 0; patch < patches; ++patch) {
        const std::size_t base = static_cast<std::size_t>(patch) * 16u;
        if (base + 16u > control.size()) break;

        float grid[16][3];
        for (int i = 0; i < 16; ++i) {
            for (int c = 0; c < 3; ++c) grid[i][c] = control[base + static_cast<std::size_t>(i)].position[c];
        }

        const GeVertex& template_vertex = control[base];
        const std::size_t row_length = static_cast<std::size_t>(u_div) + 1u;

        std::vector<GeVertex> points;
        points.reserve(row_length * (static_cast<std::size_t>(v_div) + 1u));

        for (std::uint32_t j = 0; j <= v_div; ++j) {
            const float t = static_cast<float>(j) / static_cast<float>(v_div);
            for (std::uint32_t i = 0; i <= u_div; ++i) {
                const float s = static_cast<float>(i) / static_cast<float>(u_div);
                GeVertex vertex = template_vertex;
                evaluate_patch(spline, grid, s, t, vertex.position);
                points.push_back(vertex);
            }
        }

        for (std::uint32_t j = 0; j < v_div; ++j) {
            for (std::uint32_t i = 0; i < u_div; ++i) {
                const std::size_t a = static_cast<std::size_t>(j) * row_length + i;
                const std::size_t b = a + 1u;
                const std::size_t c = a + row_length;
                const std::size_t d = c + 1u;
                tessellated.push_back(points[a]);
                tessellated.push_back(points[b]);
                tessellated.push_back(points[d]);
                tessellated.push_back(points[a]);
                tessellated.push_back(points[d]);
                tessellated.push_back(points[c]);
            }
        }
    }

    emit_primitive(3u, tessellated, result);
}

void GeContext::run_transfer() {
    const std::uint32_t width = state_.transfer_size & 0x7FFu;
    const std::uint32_t height = (state_.transfer_size >> 16) & 0x7FFu;
    if (width == 0 || height == 0) return;

    const std::uint32_t src_x = state_.transfer_src_pos & 0x7FFu;
    const std::uint32_t src_y = (state_.transfer_src_pos >> 16) & 0x7FFu;
    const std::uint32_t dst_x = state_.transfer_dst_pos & 0x7FFu;
    const std::uint32_t dst_y = (state_.transfer_dst_pos >> 16) & 0x7FFu;

    // The width registers carry the row stride in pixels in their low 16 bits;
    // when they are zero the row is simply the transfer width.
    const std::uint32_t src_stride = (state_.transfer_src_width & 0xFFFFu) != 0
                                         ? (state_.transfer_src_width & 0xFFFFu)
                                         : width;
    const std::uint32_t dst_stride = (state_.transfer_dst_width & 0xFFFFu) != 0
                                         ? (state_.transfer_dst_width & 0xFFFFu)
                                         : width;

    const std::size_t src_size = transfer_pixel_size(state_.transfer_src_width >> 16);
    const std::size_t dst_size = transfer_pixel_size(state_.transfer_dst_width >> 16);

    for (std::uint32_t y = 0; y < height; ++y) {
        for (std::uint32_t x = 0; x < width; ++x) {
            const std::uint32_t src_address =
                resolve_vram(state_.transfer_src +
                             ((src_y + y) * src_stride + (src_x + x)) * static_cast<std::uint32_t>(src_size));
            const std::uint32_t dst_address =
                resolve_vram(state_.transfer_dst +
                             ((dst_y + y) * dst_stride + (dst_x + x)) * static_cast<std::uint32_t>(dst_size));

            std::uint32_t value = 0;
            if (src_size == 4u) {
                (void)memory_.read_u32(src_address, value);
            } else if (src_size == 2u) {
                std::uint16_t half = 0;
                (void)memory_.read_u16(src_address, half);
                value = half;
            } else {
                std::uint8_t byte = 0;
                (void)memory_.read_u8(src_address, byte);
                value = byte;
            }

            if (dst_size == 4u) {
                (void)memory_.write_u32(dst_address, value);
            } else if (dst_size == 2u) {
                (void)memory_.write_u16(dst_address, static_cast<std::uint16_t>(value & 0xFFFFu));
            } else {
                (void)memory_.write_u8(dst_address, static_cast<std::uint8_t>(value & 0xFFu));
            }
        }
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
        case GeCommand::Iaddr:
            index_address_ = PspMemory::kRamBase + argument;
            state_.index_address = index_address_;
            break;
        case GeCommand::Prim:
            draw_primitive((argument >> kPrimTypeShift) & kPrimTypeMask,
                           argument & kPrimCountMask, result);
            if (result.status != GeListStatus::Completed) {
                result.stop_address = pc;
                return result;
            }
            break;
        case GeCommand::Bezier:
            draw_patches(false, argument, result);
            if (result.status != GeListStatus::Completed) {
                result.stop_address = pc;
                return result;
            }
            break;
        case GeCommand::Spline:
            draw_patches(true, argument, result);
            if (result.status != GeListStatus::Completed) {
                result.stop_address = pc;
                return result;
            }
            break;
        case GeCommand::TransferStart:
            run_transfer();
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
