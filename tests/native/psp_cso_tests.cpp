#include <cstdint>
#include <cstring>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

#include <zlib.h>

#include "psp_block_source.h"
#include "psp_cso_block_source.h"

namespace {

int failures = 0;

void expect(bool condition, const std::string& name) {
    if (!condition) {
        ++failures;
        std::cerr << "FAIL: " << name << "\n";
    }
}

void put_u16(std::vector<std::uint8_t>& data, std::size_t offset, std::uint16_t value) {
    data[offset] = static_cast<std::uint8_t>(value & 0xFFu);
    data[offset + 1] = static_cast<std::uint8_t>((value >> 8u) & 0xFFu);
}

void put_u32(std::vector<std::uint8_t>& data, std::size_t offset, std::uint32_t value) {
    for (int i = 0; i < 4; ++i) data[offset + static_cast<std::size_t>(i)] = static_cast<std::uint8_t>((value >> (i * 8)) & 0xFFu);
}

void put_u64(std::vector<std::uint8_t>& data, std::size_t offset, std::uint64_t value) {
    for (int i = 0; i < 8; ++i) data[offset + static_cast<std::size_t>(i)] = static_cast<std::uint8_t>((value >> (i * 8)) & 0xFFu);
}

std::vector<std::uint8_t> deflate_raw(const std::vector<std::uint8_t>& input) {
    std::vector<std::uint8_t> output(compressBound(input.size()) + 16);
    z_stream stream{};
    stream.next_in = const_cast<Bytef*>(input.data());
    stream.avail_in = static_cast<uInt>(input.size());
    stream.next_out = output.data();
    stream.avail_out = static_cast<uInt>(output.size());
    deflateInit2(&stream, Z_BEST_COMPRESSION, Z_DEFLATED, -15, 8, Z_DEFAULT_STRATEGY);
    deflate(&stream, Z_FINISH);
    const std::size_t produced = stream.total_out;
    deflateEnd(&stream);
    output.resize(produced);
    return output;
}

// Builds a two-block CSO image: block 0 deflate-compressed, block 1 stored.
std::vector<std::uint8_t> build_cso(const std::vector<std::uint8_t>& block0,
                                    const std::vector<std::uint8_t>& block1) {
    const std::uint32_t block_size = 2048;
    const auto compressed = deflate_raw(block0);

    const std::size_t header_size = 24;
    const std::size_t index_size = 2 * 4;
    const std::size_t block0_offset = header_size + index_size;
    const std::size_t block0_length = 2 + compressed.size();
    const std::size_t block1_offset = (block0_offset + block0_length + 3u) & ~static_cast<std::size_t>(3u);

    std::vector<std::uint8_t> image(block1_offset + block1.size(), 0);
    std::memcpy(image.data(), "CISO", 4);
    put_u32(image, 4, static_cast<std::uint32_t>(header_size));
    put_u64(image, 8, static_cast<std::uint64_t>(block_size) * 2u);
    put_u32(image, 16, block_size);
    image[20] = 1; // version
    image[21] = 0; // align shift

    put_u32(image, header_size, static_cast<std::uint32_t>(block0_offset)); // compressed
    put_u32(image, header_size + 4, static_cast<std::uint32_t>(block1_offset) | 0x80000000u); // plain

    put_u16(image, block0_offset, static_cast<std::uint16_t>(compressed.size()));
    std::memcpy(image.data() + block0_offset + 2, compressed.data(), compressed.size());
    std::memcpy(image.data() + block1_offset, block1.data(), block1.size());
    return image;
}

} // namespace

int main() {
    std::vector<std::uint8_t> block0(2048, 0x41); // "AAA..."
    std::vector<std::uint8_t> block1(2048, 0);
    for (std::size_t i = 0; i < block1.size(); ++i) block1[i] = static_cast<std::uint8_t>(i & 0xFFu);

    const auto image = build_cso(block0, block1);
    auto backing = std::make_shared<vr::psp::PspMemoryBlockSource>(
        std::span<const std::uint8_t>(image.data(), image.size()));

    auto source = vr::psp::PspCsoBlockSource::open(backing);
    expect(source != nullptr, "cso opens");
    if (source != nullptr) {
        expect(source->size() == 4096u, "cso reports logical size");
        expect(source->block_count() == 2u, "cso block count");
        expect(source->block_size() == 2048u, "cso block size");

        std::vector<std::uint8_t> whole(4096);
        expect(source->read(0, std::span<std::uint8_t>(whole.data(), whole.size())) == vr::psp::PspStorageStatus::Ok,
               "cso reads whole image");
        expect(std::memcmp(whole.data(), block0.data(), block0.size()) == 0, "cso block 0 decompresses");
        expect(std::memcmp(whole.data() + 2048, block1.data(), block1.size()) == 0, "cso block 1 stored");

        // A read that straddles the block boundary must stitch both blocks.
        std::vector<std::uint8_t> straddle(16);
        expect(source->read(2040, std::span<std::uint8_t>(straddle.data(), straddle.size())) ==
                   vr::psp::PspStorageStatus::Ok,
               "cso straddling read");
        expect(straddle[0] == 0x41 && straddle[8] == 0x00 && straddle[15] == 0x07, "cso straddle bytes");

        expect(source->read(4090, std::span<std::uint8_t>(straddle.data(), straddle.size())) ==
                   vr::psp::PspStorageStatus::OutOfRange,
               "cso rejects past-the-end read");
    }

    // Wrong magic is rejected rather than parsed as garbage.
    auto broken = image;
    std::memcpy(broken.data(), "XXXX", 4);
    auto bad_backing = std::make_shared<vr::psp::PspMemoryBlockSource>(
        std::span<const std::uint8_t>(broken.data(), broken.size()));
    expect(vr::psp::PspCsoBlockSource::open(bad_backing) == nullptr, "cso rejects bad magic");

    if (failures != 0) {
        std::cerr << failures << " cso tests failed\n";
        return 1;
    }
    std::cout << "all cso tests passed\n";
    return 0;
}
