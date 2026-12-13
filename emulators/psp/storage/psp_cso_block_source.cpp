#include "psp_cso_block_source.h"

#include <cstring>

#include <zlib.h>

namespace vr::psp {
namespace {

constexpr std::uint32_t kMagic = 0x4F534943u; // "CISO"
constexpr std::uint32_t kHeaderSize = 24u;
constexpr std::uint32_t kPlainBlockFlag = 0x80000000u;

[[nodiscard]] std::uint16_t read_u16(const std::uint8_t* data) noexcept {
    return static_cast<std::uint16_t>(data[0]) | static_cast<std::uint16_t>(static_cast<std::uint16_t>(data[1]) << 8u);
}

[[nodiscard]] std::uint32_t read_u32(const std::uint8_t* data) noexcept {
    return static_cast<std::uint32_t>(data[0]) |
           (static_cast<std::uint32_t>(data[1]) << 8u) |
           (static_cast<std::uint32_t>(data[2]) << 16u) |
           (static_cast<std::uint32_t>(data[3]) << 24u);
}

[[nodiscard]] std::uint64_t read_u64(const std::uint8_t* data) noexcept {
    return static_cast<std::uint64_t>(read_u32(data)) |
           (static_cast<std::uint64_t>(read_u32(data + 4)) << 32u);
}

[[nodiscard]] bool inflate_raw(const std::uint8_t* source, std::size_t source_size,
                               std::uint8_t* dest, std::size_t dest_size) noexcept {
    z_stream stream{};
    stream.next_in = const_cast<Bytef*>(source);
    stream.avail_in = static_cast<uInt>(source_size);
    stream.next_out = dest;
    stream.avail_out = static_cast<uInt>(dest_size);
    // Negative window bits select raw deflate, which is what CSO stores.
    if (inflateInit2(&stream, -15) != Z_OK) return false;
    const int status = inflate(&stream, Z_FINISH);
    inflateEnd(&stream);
    return status == Z_STREAM_END;
}

} // namespace

std::unique_ptr<PspCsoBlockSource> PspCsoBlockSource::open(std::shared_ptr<PspBlockSource> backing) {
    if (backing == nullptr) return nullptr;
    std::uint8_t header[kHeaderSize]{};
    if (backing->read(0, std::span<std::uint8_t>(header, sizeof(header))) != PspStorageStatus::Ok) return nullptr;
    if (read_u32(header) != kMagic) return nullptr;

    std::unique_ptr<PspCsoBlockSource> source(new PspCsoBlockSource());
    source->backing_ = std::move(backing);
    source->header_size_ = read_u32(header + 4);
    source->image_size_ = read_u64(header + 8);
    source->block_size_ = read_u32(header + 16);
    source->align_ = header[21];

    if (source->header_size_ < kHeaderSize) return nullptr;
    if (source->block_size_ == 0u || source->block_size_ > 64u * 1024u) return nullptr;
    if (source->align_ > 16u) return nullptr;
    if (source->image_size_ == 0u) return nullptr;

    const std::uint64_t blocks = (source->image_size_ + source->block_size_ - 1u) / source->block_size_;
    if (blocks == 0u || blocks > 0x1000000u) return nullptr;
    source->block_count_ = static_cast<std::uint32_t>(blocks);

    std::vector<std::uint8_t> table(static_cast<std::size_t>(source->block_count_) * 4u);
    if (source->backing_->read(source->header_size_, std::span<std::uint8_t>(table.data(), table.size())) !=
        PspStorageStatus::Ok) {
        return nullptr;
    }
    source->index_table_.resize(source->block_count_);
    for (std::uint32_t i = 0; i < source->block_count_; ++i) {
        source->index_table_[i] = read_u32(table.data() + static_cast<std::size_t>(i) * 4u);
    }
    return source;
}

PspStorageStatus PspCsoBlockSource::read_block(std::uint32_t index, std::vector<std::uint8_t>& out) const noexcept {
    if (index >= block_count_) return PspStorageStatus::OutOfRange;
    const std::uint32_t entry = index_table_[index];
    const std::uint64_t block_offset = static_cast<std::uint64_t>(entry & ~kPlainBlockFlag) << align_;

    // The final block may be short; the reader still returns block_size bytes and
    // the caller trims to the image size.
    const std::size_t length = block_size_;

    if ((entry & kPlainBlockFlag) != 0u) {
        out.resize(length);
        return backing_->read(block_offset, std::span<std::uint8_t>(out.data(), out.size()));
    }

    std::uint8_t size_bytes[2]{};
    if (backing_->read(block_offset, std::span<std::uint8_t>(size_bytes, sizeof(size_bytes))) != PspStorageStatus::Ok) {
        return PspStorageStatus::ReadFailed;
    }
    const std::size_t compressed_size = read_u16(size_bytes);
    if (compressed_size == 0u) return PspStorageStatus::ReadFailed;

    std::vector<std::uint8_t> compressed(compressed_size);
    if (backing_->read(block_offset + 2u, std::span<std::uint8_t>(compressed.data(), compressed.size())) !=
        PspStorageStatus::Ok) {
        return PspStorageStatus::ReadFailed;
    }

    out.resize(length);
    if (!inflate_raw(compressed.data(), compressed.size(), out.data(), out.size())) {
        return PspStorageStatus::ReadFailed;
    }
    ++decompressed_blocks_;
    return PspStorageStatus::Ok;
}

bool PspCsoBlockSource::load_block(std::uint32_t index) const noexcept {
    if (cache_.index == index && !cache_.data.empty()) return true;
    std::vector<std::uint8_t> data;
    if (read_block(index, data) != PspStorageStatus::Ok) return false;
    cache_.index = index;
    cache_.data = std::move(data);
    return true;
}

PspStorageStatus PspCsoBlockSource::read(std::uint64_t offset, std::span<std::uint8_t> buffer) const noexcept {
    if (buffer.empty()) return PspStorageStatus::InvalidArgument;
    if (offset >= image_size_) return PspStorageStatus::OutOfRange;
    if (offset + buffer.size() > image_size_) return PspStorageStatus::OutOfRange;

    std::size_t written = 0;
    while (written < buffer.size()) {
        const std::uint64_t position = offset + written;
        const std::uint32_t block = static_cast<std::uint32_t>(position / block_size_);
        const std::uint32_t within = static_cast<std::uint32_t>(position % block_size_);
        if (!load_block(block)) return PspStorageStatus::ReadFailed;
        const std::size_t available = cache_.data.size() - within;
        const std::size_t chunk = std::min(available, buffer.size() - written);
        std::memcpy(buffer.data() + written, cache_.data.data() + within, chunk);
        written += chunk;
    }
    return PspStorageStatus::Ok;
}

} // namespace vr::psp
