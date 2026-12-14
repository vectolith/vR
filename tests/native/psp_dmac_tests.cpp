#include <cstdint>
#include "test_store.h"
#include <iostream>

#include "hw/psp_dmac.h"
#include "memory/psp_memory.h"

namespace {

int failures = 0;

void expect(bool condition, const char* what) {
    if (!condition) {
        std::cerr << "FAIL: " << what << "\n";
        ++failures;
    }
}

} // namespace

int main() {
    using namespace vr::psp;

    PspMemory memory;
    Dmac dmac(memory);

    // Seed a source block in main RAM and a destination block in VRAM.
    const std::uint32_t source = PspMemory::kRamBase + 0x1000u;
    const std::uint32_t destination = PspMemory::kVramBase + 0x200u;
    for (std::uint32_t i = 0; i < 16u; ++i) {
        expect(memory.write_u8(source + i, static_cast<std::uint8_t>(0x40u + i)), "seed source");
    }

    // Linear transfer: memory to VRAM, 16 bytes.
    expect(dmac.write_u32(Dmac::kBase + 0u * Dmac::kChannelStride + Dmac::Src, source), "src");
    expect(dmac.write_u32(Dmac::kBase + 0u * Dmac::kChannelStride + Dmac::Dst, destination), "dst");
    expect(dmac.write_u32(Dmac::kBase + 0u * Dmac::kChannelStride + Dmac::Tag, 16u), "tag");
    expect(dmac.write_u32(Dmac::kBase + 0u * Dmac::kChannelStride + Dmac::Control,
                          Dmac::kControlFromMemory | Dmac::kControlEnabled),
           "control");

    expect(dmac.channel(0).active, "channel active after enable");
    expect(dmac.run(0) == 16u, "moved 16 bytes");
    expect(!dmac.channel(0).active, "channel idle after completion");

    for (std::uint32_t i = 0; i < 16u; ++i) {
        std::uint8_t value = 0;
        expect(memory.read_u8(destination + i, value), "read destination");
        expect(value == static_cast<std::uint8_t>(0x40u + i), "destination byte matches source");
    }
    expect(dmac.channel(0).src == source + 16u, "source advanced");
    expect(dmac.channel(0).dst == destination + 16u, "destination advanced");

    // Decrementing transfer walks backwards.
    const std::uint32_t back_source = PspMemory::kRamBase + 0x2000u;
    const std::uint32_t back_destination = PspMemory::kVramBase + 0x400u;
    for (std::uint32_t i = 0; i < 8u; ++i) {
        expect(memory.write_u8(back_source + i, static_cast<std::uint8_t>(i)), "seed back");
    }
    VR_STORE(dmac.write_u32(Dmac::kBase + 1u * Dmac::kChannelStride + Dmac::Src, back_source + 7u));
    VR_STORE(dmac.write_u32(Dmac::kBase + 1u * Dmac::kChannelStride + Dmac::Dst, back_destination + 7u));
    VR_STORE(dmac.write_u32(Dmac::kBase + 1u * Dmac::kChannelStride + Dmac::Tag, 8u));
        VR_STORE(dmac.write_u32(Dmac::kBase + 1u * Dmac::kChannelStride + Dmac::Control,
                                Dmac::kControlFromMemory | Dmac::kControlStepDecrement | Dmac::kControlEnabled));
    expect(dmac.run(1) == 8u, "decrementing moved 8 bytes");
    std::uint8_t first = 0;
    std::uint8_t last = 0;
    expect(memory.read_u8(back_destination, first), "read back first");
    expect(memory.read_u8(back_destination + 7u, last), "read back last");
    expect(first == 0u && last == 7u, "decrementing copy preserved order");

    // Disabling a channel stops it.
    VR_STORE(dmac.write_u32(Dmac::kBase + 2u * Dmac::kChannelStride + Dmac::Src, source));
    VR_STORE(dmac.write_u32(Dmac::kBase + 2u * Dmac::kChannelStride + Dmac::Dst, destination));
    VR_STORE(dmac.write_u32(Dmac::kBase + 2u * Dmac::kChannelStride + Dmac::Tag, 4u));
        VR_STORE(dmac.write_u32(Dmac::kBase + 2u * Dmac::kChannelStride + Dmac::Control,
                                Dmac::kControlFromMemory | Dmac::kControlEnabled));
    VR_STORE(dmac.write_u32(Dmac::kBase + 2u * Dmac::kChannelStride + Dmac::Control, 0u));
    expect(!dmac.channel(2).active, "channel disabled");
    expect(dmac.run(2) == 0u, "disabled channel moves nothing");

    // run_all drains every active channel.
    VR_STORE(dmac.write_u32(Dmac::kBase + 3u * Dmac::kChannelStride + Dmac::Src, source));
    VR_STORE(dmac.write_u32(Dmac::kBase + 3u * Dmac::kChannelStride + Dmac::Dst, destination + 0x100u));
    VR_STORE(dmac.write_u32(Dmac::kBase + 3u * Dmac::kChannelStride + Dmac::Tag, 4u));
        VR_STORE(dmac.write_u32(Dmac::kBase + 3u * Dmac::kChannelStride + Dmac::Control,
                                Dmac::kControlFromMemory | Dmac::kControlEnabled));
    expect(dmac.run_all() == 4u, "run_all drained channel 3");

    if (failures != 0) {
        std::cerr << failures << " DMAC tests failed\n";
        return 1;
    }
    std::cout << "DMAC tests passed\n";
    return 0;
}
