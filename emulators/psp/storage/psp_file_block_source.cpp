#include "psp_file_block_source.h"

#include <ios>

namespace vr::psp {

PspFileBlockSource::~PspFileBlockSource() {
    close();
}

PspStorageStatus PspFileBlockSource::open(const std::string& path) {
    close();
    if (path.empty()) return PspStorageStatus::InvalidArgument;

    stream_.open(path, std::ios::binary);
    if (!stream_.is_open()) return PspStorageStatus::InvalidArgument;

    stream_.seekg(0, std::ios::end);
    const auto end = stream_.tellg();
    if (end <= 0) {
        close();
        return PspStorageStatus::InvalidArgument;
    }

    size_ = static_cast<std::uint64_t>(end);
    stream_.seekg(0, std::ios::beg);
    return PspStorageStatus::Ok;
}

void PspFileBlockSource::close() noexcept {
    if (stream_.is_open()) stream_.close();
    size_ = 0;
}

std::uint64_t PspFileBlockSource::size() const noexcept {
    return size_;
}

PspStorageStatus PspFileBlockSource::read(
    std::uint64_t offset, std::span<std::uint8_t> buffer) const noexcept {
    if (!stream_.is_open() || size_ == 0) return PspStorageStatus::InvalidArgument;
    if (offset > size_ || static_cast<std::uint64_t>(buffer.size()) > size_ - offset) {
        return PspStorageStatus::OutOfRange;
    }
    if (buffer.empty()) return PspStorageStatus::Ok;

    stream_.clear();
    stream_.seekg(static_cast<std::streamoff>(offset), std::ios::beg);
    if (!stream_.good()) return PspStorageStatus::ReadFailed;

    stream_.read(reinterpret_cast<char*>(buffer.data()),
                 static_cast<std::streamsize>(buffer.size()));
    if (stream_.gcount() != static_cast<std::streamsize>(buffer.size())) {
        stream_.clear();
        return PspStorageStatus::ReadFailed;
    }
    return PspStorageStatus::Ok;
}

} // namespace vr::psp
