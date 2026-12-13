#include "psp_ge.h"
#include "psp_ge_registers.h"
#include "psp_memory.h"

#include <cmath>
#include <cstdlib>
#include <cstring>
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

std::uint32_t float_word(float value) {
    std::uint32_t out = 0;
    std::memcpy(&out, &value, sizeof(out));
    return out;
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
        const std::uint32_t vtype = kTexCoord8Bit | kColor565 | kPosition16Bit;
        expect(ge_vertex_word_count(vtype) == 4, "vertex word count");
        expect(ge_vertex_word_count(vtype | kNormal8Bit) == 5, "8-bit normals add one word");
        expect(ge_vertex_word_count(vtype | kNormal16Bit) == 6, "16-bit normals add two words");
        expect(ge_vertex_word_count(vtype | kNormalFloat) == 7, "float normals add three words");
        expect(ge_vertex_word_count(vtype | kNormal8Bit | kThrough) == 0, "through mode rejects normals");
        expect(ge_vertex_word_count(vtype | (1u << 18)) == 0, "morph unsupported");
        expect(ge_vertex_word_count(vtype | kWeight8Bit) == 0, "weights unsupported");
        expect(ge_index_type(vtype) == GeIndexType::None, "no index stream by default");
        expect(ge_index_type(vtype | kIndex8Bit) == GeIndexType::U8, "8-bit index stream");
        expect(ge_index_type(vtype | kIndex16Bit) == GeIndexType::U16, "16-bit index stream");
        expect(ge_index_type(vtype | kIndex8Bit) == GeIndexType::U8, "index type ignores position bits");
        expect(ge_vertex_word_count(vtype | kIndex16Bit) == 4, "index bits do not change size");
        expect(ge_vertex_is_through(vtype | kThrough), "through mode detected");
        expect(!ge_vertex_is_through(vtype), "transform mode detected");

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

        const std::uint32_t vtype = kTexCoord8Bit | kColor565 | kPosition16Bit | kThrough;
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

        const std::vector<std::uint32_t> registers = {cmd(0x7B, 0x3F8000u), cmd(0xED, 0), cmd(0x0F, 0)};
        for (std::size_t i = 0; i < registers.size(); ++i) {
            memory.write_u32(PspMemory::kRamBase + static_cast<std::uint32_t>(i * 4), registers[i]);
        }
        const GeListResult finished = context.run(PspMemory::kRamBase);
        expect(finished.status == GeListStatus::Finished, "finish ends the list");
        expect(state.lighting.lights[0].attenuation[0] > 0.0f, "0x7B decodes as light attenuation");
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

        const std::uint32_t vtype = kTexCoord8Bit | kColor565 | kPosition16Bit | kThrough;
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

    {
        PspMemory memory;
        GeState state;
        state.texture_format = GeTextureFormat::Rgba8888;
        state.texture_width = 8;
        state.texture_height = 8;
        state.texture_stride = 8;
        state.texture_address = 0x1F0000u;
        state.texture_func_mode = 3u;
        state.texture_swizzle = true;

        const std::uint32_t base = PspMemory::kVramBase + 0x1F0000u;
        memory.write_u32(base + 0u, 0xFFFF0000u);   // texel (0,0) of the first tile
        memory.write_u32(base + 128u, 0xFF00FF00u); // texel (4,0): second 16-byte tile

        GeTextureSampler sampler(memory, state);
        expect(sampler.usable(), "swizzled sampler usable");
        expect(sampler.sample(0.0625f, 0.0625f) == 0xFFFF0000u, "swizzled texel 0");
        expect(sampler.sample(0.5625f, 0.0625f) == 0xFF00FF00u, "swizzled texel crosses the tile");

        state.texture_swizzle = false;
        expect(sampler.sample(0.5625f, 0.0625f) != 0xFF00FF00u, "linear layout differs from swizzled");
    }

    {
        GeState state;
        const std::uint32_t one = 0x3F0000u;
        const std::uint32_t zero = 0u;
        const std::uint32_t rows[12] = {one, zero, zero,
                                        zero, one, zero,
                                        zero, zero, one,
                                        one, one, one};
        for (const std::uint32_t word : rows) {
            expect(state.write_command(GeCommand::WorldMatrixData, word), "matrix word accepted");
        }
        expect(std::fabs(state.transform.world.m[0][0] - 1.0f) < 1e-5f, "matrix row 0 scale");
        expect(std::fabs(state.transform.world.m[1][0]) < 1e-5f, "matrix spacing");
        expect(std::fabs(state.transform.world.m[3][0] - 1.0f) < 1e-5f, "matrix translation row");
        expect(!state.transform.projection_loaded, "world matrix does not mark projection");

        for (const std::uint32_t word : rows) {
            expect(state.write_command(GeCommand::ProjMatrixData, word), "projection word accepted");
        }
        expect(state.transform.projection_loaded, "projection marked loaded");

        expect(state.write_command(GeCommand::ViewportXCenter, 0x4A0000u), "viewport centre accepted");
        expect(std::fabs(state.transform.viewport_center[0] - 2048.0f) < 1e-3f, "viewport centre 2048");
        expect(state.write_command(GeCommand::OffsetX, 0x20u << 16), "offset accepted");
        expect(state.transform.offset_x == 32, "offset reaches the transform unit");

        GeTransformState transform;
        transform.viewport_scale[0] = 16.0f;
        transform.viewport_scale[1] = 16.0f;
        transform.projection = ge_matrix_identity();

        float screen[3]{0.0f, 0.0f, 0.0f};
        const float model[3]{0.5f, 0.25f, -2.0f};
        expect(ge_transform_project(transform, model, screen), "point in front projects");
        expect(std::fabs(screen[0] - 0.25f) < 1e-4f, "projected x");
        expect(std::fabs(screen[1] - 0.125f) < 1e-4f, "projected y");
        expect(std::fabs(screen[2]) < 1e-4f, "projected depth at the far plane");

        transform.offset_x = 32;
        expect(ge_transform_project(transform, model, screen), "offset projection");
        expect(std::fabs(screen[0] - 2.25f) < 1e-4f, "projected x includes offset");

        const float behind[3]{0.0f, 0.0f, 2.0f};
        expect(!ge_transform_project(transform, behind, screen), "point behind the eye rejected");
    }

    {
        PspMemory memory;
        GeState state;
        GeVramTarget target(memory, memory, state);
        GeContext context(memory, target);

        const std::uint32_t vertex_base = PspMemory::kRamBase + 0x3000u;
        const std::uint32_t index_base = PspMemory::kRamBase + 0x3800u;
        const std::uint32_t verts[6] = {0x00000000u, 0x00000000u,
                                        0x00000400u, 0x00000000u,
                                        0x04000000u, 0x00000000u};
        for (std::size_t i = 0; i < 6; ++i) {
            memory.write_u32(vertex_base + static_cast<std::uint32_t>(i * 4), verts[i]);
        }
        // Indices 2, 0, 1 so the triangle only appears if the stream is honoured.
        memory.write_u32(index_base, 0x00000102u);

        const std::vector<std::uint32_t> list = {
            cmd(0x12, kPosition16Bit | kThrough | kIndex8Bit),
            cmd(0x01, 0x3000),
            cmd(0x02, 0x3800),
            cmd(0x04, (3u << 16) | 3u),
            cmd(0x0C, 0)
        };
        for (std::size_t i = 0; i < list.size(); ++i) {
            memory.write_u32(PspMemory::kRamBase + static_cast<std::uint32_t>(i * 4), list[i]);
        }
        const GeListResult result = context.run(PspMemory::kRamBase);
        expect(result.status == GeListStatus::Completed, "indexed list completes");
        expect(result.vertices == 3, "three indexed vertices decoded");
        expect(result.draw_calls == 1, "indexed draw issued");
        expect(target.read_color(10, 10) != 0u, "indexed triangle painted");
        expect(context.index_address() == index_base + 3u, "index cursor advanced");
    }

    {
        PspMemory memory;
        GeState state;
        GeVramTarget target(memory, memory, state);
        GeContext context(memory, target);

        const std::uint32_t vertex_base = PspMemory::kRamBase + 0x4000u;
        const float triangle[9] = {0.0f, 0.0f, -2.0f, 64.0f, 0.0f, -2.0f, 0.0f, 64.0f, -2.0f};
        for (std::size_t i = 0; i < 9; ++i) {
            memory.write_u32(vertex_base + static_cast<std::uint32_t>(i * 4), float_word(triangle[i]));
        }

        const std::uint32_t one = 0x3F0000u;
        const std::uint32_t minus_one = 0xBF0000u;
        const std::uint32_t rows[12] = {one, 0u, 0u, 0u, one, 0u, 0u, 0u, one, 0u, 0u, minus_one};

        std::vector<std::uint32_t> list;
        list.push_back(cmd(0x12, kPositionFloat));
        list.push_back(cmd(0x42, 0x430000u)); // viewport x scale 16
        list.push_back(cmd(0x43, 0x430000u)); // viewport y scale 16
        list.push_back(cmd(0x45, 0u));        // viewport x centre 0
        list.push_back(cmd(0x46, 0u));        // viewport y centre 0
        for (const std::uint32_t word : rows) list.push_back(cmd(0x3F, word));
        list.push_back(cmd(0x01, 0x4000));
        list.push_back(cmd(0x04, (3u << 16) | 3u));
        list.push_back(cmd(0x0C, 0u));

        for (std::size_t i = 0; i < list.size(); ++i) {
            memory.write_u32(PspMemory::kRamBase + static_cast<std::uint32_t>(i * 4), list[i]);
        }
        const GeListResult result = context.run(PspMemory::kRamBase);
        expect(result.status == GeListStatus::Completed, "transformed list completes");
        expect(result.vertices == 3, "transformed vertices decoded");
        expect(context.state().transform.projection_loaded, "list loaded a projection matrix");
        expect(target.read_color(10, 10) != 0u, "transformed triangle painted in screen space");
    }

    {
        PspMemory memory;
        GeState state;
        state.texture_format = GeTextureFormat::Dxt1;
        state.texture_width = 4;
        state.texture_height = 4;
        state.texture_stride = 4;
        state.texture_address = 0x1E0000u;
        state.texture_func_mode = 3u;

        const std::uint32_t base = PspMemory::kVramBase + 0x1E0000u;
        memory.write_u16(base + 0u, 0xF800u); // red
        memory.write_u16(base + 2u, 0x001Fu); // blue
        memory.write_u32(base + 4u, 0x00000000u);

        GeTextureSampler sampler(memory, state);
        expect(sampler.usable(), "dxt1 usable");
        expect(sampler.sample(0.125f, 0.125f) == 0xFFFF0000u, "dxt1 first colour");

        memory.write_u32(base + 4u, 0x55555555u);
        expect(sampler.sample(0.125f, 0.125f) == 0xFF0000FFu, "dxt1 second colour");

        memory.write_u32(base + 4u, 0xAAAAAAAAu); // index 2 everywhere
        const std::uint32_t blended = sampler.sample(0.125f, 0.125f);
        expect(near_channel(blended, 16, 170, 4), "dxt1 two thirds red");
        expect(near_channel(blended, 0, 85, 4), "dxt1 one third blue");
    }

    {
        PspMemory memory;
        GeState state;
        state.texture_format = GeTextureFormat::Dxt5;
        state.texture_width = 4;
        state.texture_height = 4;
        state.texture_stride = 4;
        state.texture_address = 0x1E1000u;
        state.texture_func_mode = 3u;

        const std::uint32_t base = PspMemory::kVramBase + 0x1E1000u;
        memory.write_u8(base + 0u, 255u);
        memory.write_u8(base + 1u, 0u);
        memory.write_u32(base + 2u, 0u);
        memory.write_u16(base + 6u, 0u);
        memory.write_u16(base + 8u, 0xFFFFu);
        memory.write_u16(base + 10u, 0x0000u);
        memory.write_u32(base + 12u, 0u);

        GeTextureSampler sampler(memory, state);
        expect(sampler.sample(0.125f, 0.125f) == 0xFFFFFFFFu, "dxt5 opaque white");

        // Index 1 selects the second endpoint, which is transparent here.
        // The 3-bit index stream starts at an unaligned byte, so write bytes.
        memory.write_u8(base + 2u, 1u);
        memory.write_u8(base + 3u, 0u);
        expect((sampler.sample(0.125f, 0.125f) >> 24) == 0u, "dxt5 endpoint alpha follows the indices");
    }

        {
            // Fog registers decode, and the factor is linear in window depth
            // between the Fog1 near/far endpoints.
            GeState state;
            expect(state.write_command(GeCommand::FogEnable, 1), "fog enable accepted");
            expect(state.fog_enabled, "fog enabled");
            expect(state.write_command(GeCommand::Fog1, (0x8000u << 16) | 0x2000u), "fog1 accepted");
            expect(state.fog_near == 0x2000, "fog near decoded");
            expect(state.fog_far == 0x8000, "fog far decoded");
            expect(state.write_command(GeCommand::Fog2, 0x0010u | (0x0020u << 16)), "fog2 accepted");
            expect(std::fabs(state.fog_slope - 1.0f) < 1e-4f, "fog slope is 1/16 units");
            expect(std::fabs(state.fog_offset - 2.0f) < 1e-4f, "fog offset is 1/16 units");
            expect(state.write_command(GeCommand::FogColor, 0xFF000000u), "fog color accepted");
            expect(state.fog_color == 0xFF000000u, "fog color is opaque black");

            const std::uint32_t white = 0xFFFFFFFFu;
            expect(state.apply_fog(white, 0x1000) == white, "below fog near the fragment is untouched");
            expect(state.apply_fog(white, 0x8000) == 0xFF000000u, "at fog far the fragment is the fog colour");
            const std::uint32_t halfway = state.apply_fog(white, 0x5000);
            expect(near_channel(halfway, 0, 128, 2), "halfway fog mixes the blue channel");
            expect(near_channel(halfway, 24, 255, 0), "fog keeps the fragment opaque");

            state.fog_enabled = false;
            expect(state.write_command(GeCommand::FogEnable, 0), "fog disable accepted");
            expect(!state.fog_enabled, "fog disabled");
        }

        {
        const std::uint32_t lit_type = kTexCoord8Bit | kColor8888 | kNormal8Bit | kPosition16Bit;
        // u/v, colour, normal (0, 0, 127), position.
        const std::uint32_t words[] = {0x00402000u, 0xFFFFFFFFu, 0x007F0000u, 0x01000200u, 0x00000100u};
        GeVertex vertex;
        expect(ge_decode_vertex(lit_type, words, 5, vertex) == GeVertexLayout::Supported, "lit vertex decodes");
        expect(std::fabs(vertex.normal[0]) < 1e-4f && std::fabs(vertex.normal[1]) < 1e-4f, "8-bit normal x/y are zero");
        expect(std::fabs(vertex.normal[2] - 1.0f) < 1e-3f, "8-bit normal z is unit length");
    }

    {
        GeLightingState lighting;
        expect(lighting.write_register(0x17, 1), "lighting enable accepted");
        expect(lighting.enabled, "lighting enabled");
        expect(lighting.write_register(0x53, 4), "material update selects diffuse");
        expect(lighting.write_register(0x56, 0x00FFFFFFu), "material diffuse accepted");
        expect(lighting.write_register(0x18, 1), "light 0 enabled");
        expect(lighting.write_register(0x5F, 0), "light 0 is directional");
        expect(lighting.write_register(0x6F, 0), "light 0 direction x");
        expect(lighting.write_register(0x70, 0), "light 0 direction y");
        expect(lighting.write_register(0x71, 0xBF0000u), "light 0 direction z is -1");

        const float origin[3]{0.0f, 0.0f, 0.0f};
        const float facing[3]{0.0f, 0.0f, 1.0f};
        const float away[3]{0.0f, 0.0f, -1.0f};
        expect(lighting.shade(origin, facing) == 0xFFFFFFFFu, "vertex facing the light is fully lit");
        expect(lighting.shade(origin, away) == 0xFF000000u, "vertex facing away keeps only ambient");

        expect(lighting.write_register(0x5F, 1), "light 0 becomes a point light");
        expect(lighting.write_register(0x65, 0x3F0000u), "point light position z is 1");
        expect(lighting.write_register(0x6F, 0), "point light direction reset");
        expect(lighting.write_register(0x70, 0), "point light direction reset y");
        expect(lighting.write_register(0x71, 0xBF0000u), "point light direction reset z");
        expect(lighting.write_register(0x7B, 0x3F0000u), "constant attenuation 1");
        expect(lighting.write_register(0x7C, 0), "linear attenuation 0");
        expect(lighting.write_register(0x7D, 0), "quadratic attenuation 0");
        expect(std::fabs(lighting.lights[0].position[2] - 1.0f) < 1e-3f, "point light position decoded");
        expect(lighting.shade(origin, facing) == 0xFFFFFFFFu, "point light at distance 1 is unattenuated");

        expect(lighting.write_register(0x7B, 0x400000u), "constant attenuation 2");
        const std::uint32_t dim = lighting.shade(origin, facing);
        expect(((dim >> 16) & 0xFFu) >= 126u && ((dim >> 16) & 0xFFu) <= 130u, "constant attenuation 2 halves the light");

        expect(!lighting.write_register(0xBE, 0), "an unrelated register is not a lighting register");
    }

    if (failures != 0) {
            std::cerr << failures << " GE tests failed\n";
        return EXIT_FAILURE;
    }
    std::cout << "All GE tests passed\n";
    return EXIT_SUCCESS;
}
