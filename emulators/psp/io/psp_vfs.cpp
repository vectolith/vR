#include "psp_vfs.h"

#include "../cpu/psp_errors.h"

#include <cstring>
#include <sys/stat.h>

namespace vr::psp {
namespace {

bool has_parent_segment(const std::string& path) {
    std::size_t start = 0;
    while (start <= path.size()) {
        const std::size_t end = path.find('/', start);
        const std::string segment = path.substr(start, end == std::string::npos ? std::string::npos : end - start);
        if (segment == "..") return true;
        if (end == std::string::npos) break;
        start = end + 1;
    }
    return false;
}

} // namespace

Vfs::~Vfs() { unmount(); }

void Vfs::set_root(std::string root) {
    unmount();
    root_ = std::move(root);
}

void Vfs::unmount() {
    for (auto& handle : handles_) {
        if (handle.file != nullptr) std::fclose(handle.file);
    }
    handles_.clear();
    root_.clear();
    next_id_ = 1;
}

bool Vfs::resolve(const std::string& guest_path, std::string& host_path) const {
    if (root_.empty()) return false;
    if (guest_path.empty() || guest_path.size() > 1024u) return false;
    if (has_parent_segment(guest_path)) return false;

    std::string relative = guest_path;
    while (!relative.empty() && relative.front() == '/') relative.erase(relative.begin());
    if (relative.empty()) return false;

    // A NUL inside the guest string would let a caller smuggle a second path past
    // the checks above.
    if (relative.find('\0') != std::string::npos) return false;
    if (relative.find(':') != std::string::npos) return false;

    host_path = root_;
    if (!host_path.empty() && host_path.back() != '/') host_path.push_back('/');
    host_path += relative;
    return true;
}

Vfs::Handle* Vfs::find(std::int32_t id) {
    for (auto& handle : handles_) {
        if (handle.id == id) return &handle;
    }
    return nullptr;
}

const Vfs::Handle* Vfs::find(std::int32_t id) const {
    for (const auto& handle : handles_) {
        if (handle.id == id) return &handle;
    }
    return nullptr;
}

std::int32_t Vfs::open(const std::string& guest_path, std::uint32_t flags) {
    std::string host_path;
    if (!resolve(guest_path, host_path)) return kErrorPermissionDenied;

    const bool read = (flags & static_cast<std::uint32_t>(VfsOpen::Read)) != 0u;
    const bool write = (flags & static_cast<std::uint32_t>(VfsOpen::Write)) != 0u;
    const bool create = (flags & static_cast<std::uint32_t>(VfsOpen::Create)) != 0u;
    const bool truncate = (flags & static_cast<std::uint32_t>(VfsOpen::Truncate)) != 0u;
    const bool append = (flags & static_cast<std::uint32_t>(VfsOpen::Append)) != 0u;

    if (flags == 0u) return kErrorInvalidArgument;

    bool exists = false;
    if (const std::FILE* probe = std::fopen(host_path.c_str(), "rb"); probe != nullptr) {
        exists = true;
        std::fclose(const_cast<std::FILE*>(probe));
    }

    if (!exists && !create && !append) return kErrorNotFound;

    const char* mode = "rb";
    if (append) {
        mode = "ab";
    } else if (write && read) {
        mode = (truncate || !exists) ? "w+b" : "r+b";
    } else if (write) {
        mode = (truncate || !exists) ? "wb" : "r+b";
    } else if (!exists) {
        return kErrorNotFound;
    }

    std::FILE* file = std::fopen(host_path.c_str(), mode);
    if (file == nullptr) return write ? kErrorPermissionDenied : kErrorNotFound;

    Handle handle{};
    handle.id = next_id_++;
    handle.file = file;
    handle.writable = write || append;
    handle.size = -1;
    handles_.push_back(handle);
    return handles_.back().id;
}

std::int32_t Vfs::close(std::int32_t id) {
    for (auto it = handles_.begin(); it != handles_.end(); ++it) {
        if (it->id != id) continue;
        if (it->file != nullptr) std::fclose(it->file);
        handles_.erase(it);
        return 0;
    }
    return kErrorInvalidHandle;
}

std::int32_t Vfs::read(std::int32_t id, std::uint8_t* buffer, std::uint32_t count) {
    Handle* handle = find(id);
    if (handle == nullptr || handle->file == nullptr) return kErrorInvalidHandle;
    if (buffer == nullptr && count != 0u) return kErrorInvalidArgument;
    const std::size_t got = std::fread(buffer, 1, count, handle->file);
    if (got == 0u) {
        if (std::ferror(handle->file) != 0) return kErrorIo;
        return 0;
    }
    return static_cast<std::int32_t>(got);
}

std::int32_t Vfs::write(std::int32_t id, const std::uint8_t* buffer, std::uint32_t count) {
    Handle* handle = find(id);
    if (handle == nullptr || handle->file == nullptr) return kErrorInvalidHandle;
    if (!handle->writable) return kErrorPermissionDenied;
    if (buffer == nullptr && count != 0u) return kErrorInvalidArgument;
    const std::size_t put = std::fwrite(buffer, 1, count, handle->file);
    handle->size = -1;
    return static_cast<std::int32_t>(put);
}

std::int32_t Vfs::seek(std::int32_t id, std::int32_t offset, std::uint32_t whence) {
    Handle* handle = find(id);
    if (handle == nullptr || handle->file == nullptr) return kErrorInvalidHandle;
    int origin = SEEK_SET;
    switch (whence) {
    case 0u: origin = SEEK_SET; break;
    case 1u: origin = SEEK_CUR; break;
    case 2u: origin = SEEK_END; break;
    default: return kErrorInvalidArgument;
    }
    if (std::fseek(handle->file, offset, origin) != 0) return kErrorIo;
    const long position = std::ftell(handle->file);
    if (position < 0) return kErrorIo;
    return static_cast<std::int32_t>(position);
}

std::int32_t Vfs::size(std::int32_t id) {
    Handle* handle = find(id);
    if (handle == nullptr || handle->file == nullptr) return kErrorInvalidHandle;
    const long position = std::ftell(handle->file);
    if (position < 0) return kErrorIo;
    if (std::fseek(handle->file, 0, SEEK_END) != 0) return kErrorIo;
    const long length = std::ftell(handle->file);
    if (length < 0) return kErrorIo;
    if (std::fseek(handle->file, position, SEEK_SET) != 0) return kErrorIo;
    handle->size = length;
    return static_cast<std::int32_t>(length);
}

} // namespace vr::psp
