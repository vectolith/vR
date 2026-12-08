#include "psp_ge.h"
#include "psp_ge_registers.h"
#include "psp_memory.h"

#include <cmath>
#include <cstdlib>
#include <iostream>

using namespace vr::psp;

namespace {
int failures = 0;
void expect(bool condition, const char* message) {
    if (!condition) { std::cerr << "FAIL: " << message << '\n'; ++failures; }
}

std::uint32_t cmd(std::uint8_t id, std::uint32_t argument) {
    return (static_cast<std::uint32_t>(id) << 24) | (argument & 0xFFFFFFu);
}

bool near_channel(std::uint32_t argb, int shift, int expected, int tolerance = 2) {
    const int value = static_cast<int>((argb >> shift) & 0xFFu);
    return std::abs(value - expected) <= tolerance;
}
} // namespace

int main() {
    {
        GeState state;
        expect(state.write_command(GeCommand::Scissor1, 0x0102 | (0x0004u << 10)), "scissor1 accepted");
        expect(state.scissor_left == 0x102, "scissor left decoded");
        expect(state.scissor_top == 4, "scissor top decoded");
        expect(state.write_command(GeCommand::TexSize0, 0xFFFF), "texsize accepted");
        expect(state.texture_width == 256 && state.texture_height == 256, "texsize 256x256");
        expect(state.write_command(GeCommand::FrameBufWidth, 512u | (0x3u << 16)), "framebuf width");
        expect(state.frame_stride == 512, "framebuf stride");
        expect(!state.write_command(GeCommand::Bezier, 0), "bezier is not a register");
        expect(std::fabs(ge_float24(0x3F0000u) - 1.0f) < 1e-5f, "float24 one");
        expect(std::fabs(ge_float24(0x3F8000u) - 1.5f) < 1e-5f, "float24 one and a half");
    }

    {
        const std::uint32_t vtype = (1u << 9) | (1u << 10) | (1u << 12);
        expect(ge_vertex_word_count(vtype) == 4, "vertex word count");
        expect(ge_vertex_word_count(vtype | (1u << 11)) == 0, "normals unsupported");
        expect(ge_vertex_word_count(vtype | (1u << 14)) == 0, "morph unsupported");

        const std::uint32_t words[4] = {0x00002040u, 0x0000F800u,
                                        (2560u) | (2176u << 16), 4352u};
        GeVertex vertex;
        expect(ge_decode_vertex(vtype, words, 4, vertex) == GeVertexLayout::Supported,
               "vertex decodes");
        expect(std::fabs(vertex.texture[0] - 0.5f) < 1e-4f, "u8 u");
        expect(std::fabs(vertex.texture[1] - 0.25f) < 1e-4f, "u8 v");
        expect(vertex.color == 0xFFFF0000u, "5650 red expands to opaque red");
        expect(std::fabs(vertex.position[0] - 160.0f) < 1e-3f, "12.4 x");
        expect(std::fabs(vertex.position[1] - 136.0f) < 1e-3f, "12.4 y");
        expect(std::fabs(vertex.position[2] - 272.0f) < 1e-3f, "12.4 z");
    }

    {
        PspMemory memory;
        GeState state;
        GeVramTarget target(memory, memory, state);
        GeRasterizer raster(state, memory, target);

        GeRasterVertex a;
        a.color = 0xFF00FF00u;
        GeRasterVertex b = a;
        b.x = 64.0f;
        b.y = 64.0f;

        raster.draw_sprite(a, b);
        expect(target.read_color(10, 10) == 0xFF00FF00u, "sprite fills interior");
        expect(target.read_color(100, 100) == 0u, "sprite does not paint outside");

        state.scissor_right = 32;
        GeRasterVertex c;
        c.color = 0xFFFF0000u;
        GeRasterVertex d = c;
        d.x = 64.0f;
        d.y = 64.0f;
        raster.draw_sprite(c, d);
        expect(target.read_color(40, 10) == 0xFF00FF00u, "clipped region keeps old colour");
        expect(target.read_color(10, 10) == 0xFFFF0000u, "inside scissor is redrawn");
    }

    {
        PspMemory memory;
        GeState state;
        GeVramTarget target(memory, memory, state);
        GeRasterizer raster(state, memory, target);

        target.write_color(5, 5, 0xFF0000FFu);
        state.alpha_blend_enabled = true;
        state.blend_mode = 1u | (0u << 4) | (0u << 8);

        GeRasterVertex point;
        point.x = 5.0f;
        point.y = 5.0f;
        point.color = 0x80FF0000u;
        raster.draw_point(point);

        const std::uint32_t blended = target.read_color(5, 5);
        expect(near_channel(blended, 16, 128), "blend red channel");
        expect(near_channel(blended, 0, 127), "blend blue channel");
    }

    {
        PspMemory memory;
        GeState state;
        GeVramTarget target(memory, memory, state);
        GeRasterizer raster(state, memory, target);

        state.alpha_test_enabled = true;
        state.alpha_test = (6u << 8) | 0x80u;

        GeRasterVertex faint;
        faint.x = 2.0f;
        faint.y = 2.0f;
        faint.color = 0x40FFFFFFu;
        raster.draw_point(faint);
        expect(target.read_color(2, 2) == 0u, "faint fragment rejected");

        GeRasterVertex solid = faint;
        solid.color = 0xC0FFFFFFu;
        raster.draw_point(solid);
        expect(target.read_color(2, 2) == 0xC0FFFFFFu, "solid fragment kept");
    }

    {
        PspMemory memory;
        GeState state;
        GeVramTarget target(memory, memory, state);
        GeContext context(memory, target);

        const std::uint32_t vtype = (1u << 9) | (1u << 10) | (1u << 12);
        const std::uint32_t vertex_base = PspMemory::kRamBase + 0x1000u;
        const std::uint32_t vertex_words[8] = {
            0x00000000u, 0x000007E0u, 0x00000000u, 0x00000000u,
            0x00008080u, 0x000007E0u, 0x04000400u, 0x00000000u
        };
        for (std::size_t i = 0; i < 8; ++i) {
            memory.write_u32(vertex_base + static_cast<std::uint32_t>(i * 4), vertex_words[i]);
        }
        const std::vector<std::uint32_t> list = {
            cmd(0x12, vtype),
            cmd(0x01, 0x1000),
            cmd(0x04, (6u << 16) | 2u),
            cmd(0x0C, 0)
        };
        for (std::size_t i = 0; i < list.size(); ++i) {
            memory.write_u32(PspMemory::kRamBase + static_cast<std::uint32_t>(i * 4), list[i]);
        }

        const GeListResult result = context.run(PspMemory::kRamBase);
        expect(result.status == GeListStatus::Completed, "list completes on END");
        expect(result.draw_calls == 1, "one draw call issued");
        expect(result.vertices == 2, "two vertices decoded");
        expect(target.read_color(10, 10) == 0xFF00FF00u, "display list painted the sprite");
    }

    {
        PspMemory memory;
        GeState state;
        GeVramTarget target(memory, memory, state);
        GeContext context(memory, target);

        const std::vector<std::uint32_t> list = {cmd(0x05, 0), cmd(0x0C, 0)};
        for (std::size_t i = 0; i < list.size(); ++i) {
            memory.write_u32(PspMemory::kRamBase + static_cast<std::uint32_t>(i * 4), list[i]);
        }
        const GeListResult result = context.run(PspMemory::kRamBase);
        expect(result.status == GeListStatus::UnsupportedCommand, "bezier reported unsupported");
        expect(result.stop_command == 0x05u, "stop command recorded");

        const std::vector<std::uint32_t> registers = {cmd(0x7B, 0), cmd(0x0F, 0)};
        for (std::size_t i = 0; i < registers.size(); ++i) {
            memory.write_u32(PspMemory::kRamBase + static_cast<std::uint32_t>(i * 4), registers[i]);
        }
        const GeListResult finished = context.run(PspMemory::kRamBase);
        expect(finished.status == GeListStatus::Finished, "finish ends the list");
        expect(finished.unknown_registers == 1, "unknown register counted");
    }

    {
        PspMemory memory;
        GeState state;
        GeVramTarget target(memory, memory, state);
        GeContext context(memory, target);

        const std::uint32_t texture_base = PspMemory::kVramBase + 0x100000u;
        memory.write_u32(texture_base + 0, 0xFFFF0000u);
        memory.write_u32(texture_base + 4, 0xFF00FF00u);
        memory.write_u32(texture_base + 8, 0xFF0000FFu);
        memory.write_u32(texture_base + 12, 0xFFFFFFFFu);

        const std::uint32_t vtype = (1u << 9) | (1u << 10) | (1u << 12);
        const std::uint32_t vertex_base = PspMemory::kRamBase + 0x2000u;
        const std::uint32_t vertex_words[8] = {
            0x00000000u, 0xFFFFFFFFu, 0x00000000u, 0x00000000u,
            0x00008080u, 0xFFFFFFFFu, 0x04000400u, 0x00000000u
        };
        for (std::size_t i = 0; i < 8; ++i) {
            memory.write_u32(vertex_base + static_cast<std::uint32_t>(i * 4), vertex_words[i]);
        }
        const std::vector<std::uint32_t> list = {
            cmd(0x12, vtype),
            cmd(0x1E, 1),
            cmd(0xC3, 3),
            cmd(0xA0, 0x100000),
            cmd(0xA8, 2),
            cmd(0xB8, 0x0101),
            cmd(0xC9, 3),
            cmd(0x01, 0x2000),
            cmd(0x04, (6u << 16) | 2u),
            cmd(0x0C, 0)
        };
        for (std::size_t i = 0; i < list.size(); ++i) {
            memory.write_u32(PspMemory::kRamBase + static_cast<std::uint32_t>(i * 4), list[i]);
        }

        const GeListResult result = context.run(PspMemory::kRamBase);
        expect(result.status == GeListStatus::Completed, "textured list completes");
        expect(target.read_color(10, 10) == 0xFFFF0000u, "top-left texel sampled");
        expect(target.read_color(54, 10) == 0xFF00FF00u, "top-right texel sampled");
        expect(target.read_color(10, 54) == 0xFF0000FFu, "bottom-left texel sampled");
    }

    {
        PspMemory memory;
        GeState state;
        state.texture_format = GeTextureFormat::Rgba8888;
        state.texture_width = 2;
        state.texture_height = 2;
        state.texture_stride = 2;
        state.texture_address = 0x100000u;
        state.texture_func_mode = 3u; // replace

        const std::uint32_t base = PspMemory::kVramBase + 0x100000u;
        memory.write_u32(base + 0, 0xFFFF0000u);
        memory.write_u32(base + 4, 0xFF00FF00u);
        memory.write_u32(base + 8, 0xFF0000FFu);
        memory.write_u32(base + 12, 0xFFFFFFFFu);

        GeTextureSampler sampler(memory, state);
        expect(sampler.usable(), "sampler usable");

        state.texture_filter = 0;
        expect(sampler.sample(0.25f, 0.25f) == 0xFFFF0000u, "nearest hits the first texel");

        state.texture_filter = 1;
        const std::uint32_t filtered = sampler.sample(0.0f, 0.0f);
        expect(near_channel(filtered, 16, 128, 3), "bilinear blends red");
        expect(near_channel(filtered, 8, 128, 3), "bilinear blends green");
        expect(near_channel(filtered, 0, 128, 3), "bilinear wraps into the neighbour row");

        state.texture_filter = 0;
        state.texture_wrap = 2u; // mirrored repeat on U
        expect(sampler.sample(1.5f, 0.25f) == 0xFFFF0000u, "mirror wrap reflects back to column 0");
    }

    if (failures != 0) {
        std::cerr << failures << " GE tests failed\n";
        return EXIT_FAILURE;
    }
    std::cout << "All GE tests passed\n";
    return EXIT_SUCCESS;
}
