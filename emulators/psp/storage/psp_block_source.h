#pragma once

#include <cstdint>
#include <span>

namespace vr::psp {

enum class PspStorageStatus : std::uint8_t {
    Ok,
    InvalidArgument,
    OutOfRange,
    ReadFailed
};

// Random-access read-only byte source. Production disc images are far larger
// than the device memory budget, so containers read through this interface
// instead of holding the whole image in RAM.
class PspBlockSource {
public:
    virtual ~PspBlockSource() = default;

    [[nodiscard]] virtual std::uint64_t size() const noexcept = 0;

    // Reads exactly buffer.size() bytes at offset. Implementations must not
    // write a partial result: on failure the buffer content is unspecified and
    // the caller must discard it.
    [[nodiscard]] virtual PspStorageStatus read(
        std::uint64_t offset, std::span<std::uint8_t> buffer) const noexcept = 0;
};

// Zero-copy view over caller-owned bytes. The backing memory must outlive the
// source. Retained for tests, fixtures, and small synthetic images.
class PspMemoryBlockSource final : public PspBlockSource {
public:
    PspMemoryBlockSource() noexcept = default;
    explicit PspMemoryBlockSource(std::span<const std::uint8_t> bytes) noexcept;

    [[nodiscard]] std::uint64_t size() const noexcept override;
    [[nodiscard]] PspStorageStatus read(
        std::uint64_t offset, std::span<std::uint8_t> buffer) const noexcept override;

    [[nodiscard]] std::span<const std::uint8_t> bytes() const noexcept { return bytes_; }

private:
    std::span<const std::uint8_t> bytes_{};
};

} // namespace vr::psp
