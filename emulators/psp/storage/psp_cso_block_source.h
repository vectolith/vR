#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <vector>

#include "psp_block_source.h"

namespace vr::psp {

// CSO/CISO compressed disc image reader.
//
// The container is a 24-byte header, a table of one 32-bit index entry per block,
// and the blocks themselves. An index entry with the high bit set points at an
// uncompressed block; otherwise the block is a raw deflate stream whose length is
// stored in the two bytes immediately before it. The reader keeps one block
// resident so sequential reads decompress once per block.
class PspCsoBlockSource final : public PspBlockSource {
public:
    static constexpr std::uint32_t kDefaultBlockSize = 2048u;

    // Wraps a backing source. Returns nullptr when the header or index table is
    // not a valid CSO image.
    [[nodiscard]] static std::unique_ptr<PspCsoBlockSource> open(std::shared_ptr<PspBlockSource> backing);

    [[nodiscard]] std::uint64_t size() const noexcept override { return image_size_; }
    [[nodiscard]] PspStorageStatus read(
        std::uint64_t offset, std::span<std::uint8_t> buffer) const noexcept override;

    [[nodiscard]] std::uint32_t block_size() const noexcept { return block_size_; }
    [[nodiscard]] std::uint32_t block_count() const noexcept { return block_count_; }
    [[nodiscard]] std::uint32_t decompressed_blocks() const noexcept { return decompressed_blocks_; }

private:
    struct Block {
        std::uint32_t index{0};
        std::vector<std::uint8_t> data;
    };

    PspCsoBlockSource() = default;

    [[nodiscard]] bool load_block(std::uint32_t index) const noexcept;
    [[nodiscard]] PspStorageStatus read_block(std::uint32_t index, std::vector<std::uint8_t>& out) const noexcept;

    std::shared_ptr<PspBlockSource> backing_{};
    std::uint32_t header_size_{0};
    std::uint64_t image_size_{0};
    std::uint32_t block_size_{kDefaultBlockSize};
    std::uint32_t block_count_{0};
    std::uint8_t align_{0};
    std::vector<std::uint32_t> index_table_{};
    mutable Block cache_{};
    mutable std::uint32_t decompressed_blocks_{0};
};

} // namespace vr::psp
