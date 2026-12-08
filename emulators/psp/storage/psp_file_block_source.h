#pragma once

#include <cstdint>
#include <fstream>
#include <span>
#include <string>

#include "psp_block_source.h"

namespace vr::psp {

// File-backed random-access source. Reads seek the shared stream, so a single
// instance must not be used from multiple threads concurrently.
class PspFileBlockSource final : public PspBlockSource {
public:
    PspFileBlockSource() = default;
    ~PspFileBlockSource() override;

    PspFileBlockSource(const PspFileBlockSource&) = delete;
    PspFileBlockSource& operator=(const PspFileBlockSource&) = delete;

    [[nodiscard]] PspStorageStatus open(const std::string& path);
    void close() noexcept;

    [[nodiscard]] bool is_open() const noexcept { return stream_.is_open() && size_ > 0; }
    [[nodiscard]] std::uint64_t size() const noexcept override;
    [[nodiscard]] PspStorageStatus read(
        std::uint64_t offset, std::span<std::uint8_t> buffer) const noexcept override;

private:
    mutable std::ifstream stream_{};
    std::uint64_t size_{0};
};

} // namespace vr::psp
