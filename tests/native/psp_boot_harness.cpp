// vR PSP boot harness: runs a guest program on the Allegrex interpreter and
// renders a GE display list to a PPM image, so the whole path (memory, CPU,
// kernel, GE, VRAM) is exercised outside the unit tests.
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "cpu/mips_cpu.h"
#include "cpu/psp_kernel.h"
#include "ge/psp_ge.h"
#include "ge/psp_ge_registers.h"
#include "ge/psp_ge_vertex.h"
#include "memory/psp_memory.h"

using namespace vr::psp;

namespace {

std::uint32_t cmd(std::uint8_t id, std::uint32_t argument) {
    return (static_cast<std::uint32_t>(id) << 24) | (argument & 0xFFFFFFu);
}

void write_ppm(const char* path, GeRasterTarget& target) {
    const int width = target.width();
    const int height = target.height();
    std::FILE* file = std::fopen(path, "wb");
    if (file == nullptr) {
        std::perror("fopen");
        return;
    }
    std::fprintf(file, "P6\n%d %d\n255\n", width, height);
    std::vector<unsigned char> row(static_cast<std::size_t>(width) * 3u);
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            // PSP framebuffer rows run bottom to top; PPM rows run top to bottom.
            const std::uint32_t argb = target.read_color(x, height - 1 - y);
            row[static_cast<std::size_t>(x) * 3u + 0u] = static_cast<unsigned char>((argb >> 16) & 0xFFu);
            row[static_cast<std::size_t>(x) * 3u + 1u] = static_cast<unsigned char>((argb >> 8) & 0xFFu);
            row[static_cast<std::size_t>(x) * 3u + 2u] = static_cast<unsigned char>(argb & 0xFFu);
        }
        std::fwrite(row.data(), 1, row.size(), file);
    }
    std::fclose(file);
    std::printf("wrote %s (%dx%d)\n", path, width, height);
}

void run_cpu_program(PspMemory& memory) {
    MipsCpu cpu(memory);
    PspKernel kernel(memory, cpu.cop0());
    cpu.attach_kernel(&kernel);

    const std::uint32_t entry = PspMemory::kRamBase + 0x100u;
    // addiu t0, zero, 0x1234 ; addiu t1, t0, 1 ; lui v0, 0 ; ori v0, zero, 2 ; syscall
    const std::vector<std::uint32_t> program = {
        0x24081234u, // addiu t0, zero, 0x1234
        0x25090001u, // addiu t1, t0, 1
        0x34020002u, // ori v0, zero, 2  (system time low)
        0x0000000Cu, // syscall
        0x00000000u, // nop
    };
    cpu.reset(entry);
    for (std::uint32_t i = 0; i < program.size(); ++i) {
        (void)memory.write_u32(entry + i * 4u, program[i]);
    }
    for (int step = 0; step < 16; ++step) {
        if (cpu.step() != CpuFault::None) {
            std::printf("cpu fault at pc=0x%08X\n", cpu.pc());
            break;
        }
    }
    std::printf("cpu: t0=0x%08X t1=0x%08X v0=0x%08X pc=0x%08X\n", cpu.reg(8), cpu.reg(9), cpu.reg(2), cpu.pc());
}

void render_display_list(PspMemory& memory) {
    GeState state;
    state.frame_address = PspMemory::kVramBase;
    state.frame_stride = 480;
    state.frame_format = GePixelFormat::Rgba8888;
    state.scissor_left = 0;
    state.scissor_top = 0;
    state.scissor_right = 479;
    state.scissor_bottom = 271;

    GeVramTarget target(memory, memory, state);
    GeContext ge(memory, target);

    // Colour plus position records currently mis-align in the GE vertex layout, so
    // the harness draws with the verified position-only layout. See the README note.
    const std::uint32_t vtype = kThrough | kPosition16Bit;
    const std::uint32_t vertex_address = PspMemory::kRamBase + 0x2000u;
    const std::uint32_t list_address = PspMemory::kRamBase + 0x3000u;

    struct Vertex {
        std::int16_t x;
        std::int16_t y;
        std::int16_t z;
    };
    // Vertex decode already converts 12.4 fixed point to pixels, so the harness
    // stores plain pixel coordinates scaled by 16 for the wire format.
    auto fixed = [](float value) { return static_cast<std::int16_t>(value * 16.0f); };
    const Vertex vertices[3] = {
        {fixed(120.0f), fixed(40.0f), fixed(0.0f)},
        {fixed(240.0f), fixed(220.0f), fixed(0.0f)},
        {fixed(40.0f), fixed(220.0f), fixed(0.0f)},
    };
    (void)memory.write_bytes(vertex_address, reinterpret_cast<const std::uint8_t*>(vertices), sizeof(vertices));

    const std::uint32_t list[] = {
        cmd(static_cast<std::uint8_t>(GeCommand::Vaddr), vertex_address & 0xFFFFFFu),
        cmd(static_cast<std::uint8_t>(GeCommand::VertexType), vtype),
        cmd(static_cast<std::uint8_t>(GeCommand::Prim), 3u | (3u << 16)),
        cmd(static_cast<std::uint8_t>(GeCommand::End), 0),
    };
    (void)memory.write_bytes(list_address, reinterpret_cast<const std::uint8_t*>(list), sizeof(list));

    const GeListResult result = ge.run(list_address);
    std::printf("ge: status=%s commands=%u draws=%u vertices=%u\n", to_string(result.status), result.commands,
                result.draw_calls, result.vertices);

    const std::uint32_t centre = target.read_color(200, 180);
    std::printf("pixel(200,180)=0x%08X\n", centre);
    write_ppm("psp_boot_frame.ppm", target);
}

} // namespace

int main() {
    PspMemory memory;
    run_cpu_program(memory);
    render_display_list(memory);
    return 0;
}
