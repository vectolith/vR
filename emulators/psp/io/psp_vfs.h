#pragma once

#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

namespace vr::psp {

// Guest file-system open flags. These are vR's own bit values; the HLE layer maps
// whatever a guest writes into them.
enum class VfsOpen : std::uint32_t {
    Read = 1u,
    Write = 2u,
    Create = 4u,
    Truncate = 8u,
    Append = 16u
};

    // Seek bases, matching the Allegrex io whences.
    enum class VfsWhence : std::uint32_t { Set = 0, Current = 1, End = 2 };

    // One directory entry, as the HLE layer needs it to build a SceIoDirent.
    struct VfsDirEntry {
        std::string name;
        bool is_directory{false};
        std::uint64_t size{0};
        std::int64_t modified_unix{0};
    };

    // Result of a stat call. Mode bits are the HLE layer's own; it maps them onto
    // the SceIoStat attribute words.
    struct VfsStat {
        bool is_directory{false};
        std::uint64_t size{0};
        std::int64_t modified_unix{0};
        std::int64_t accessed_unix{0};
        std::int64_t created_unix{0};
    };

// A host-directory-backed virtual file system. Guest paths are relative to a
// mounted root; nothing above the root is reachable, and a path with a ".."
// component is rejected rather than clamped.
class Vfs {
public:
    Vfs() = default;
    Vfs(const Vfs&) = delete;
    Vfs& operator=(const Vfs&) = delete;
    ~Vfs();

    void set_root(std::string root);
    void unmount();

    [[nodiscard]] bool mounted() const noexcept { return !root_.empty(); }
    [[nodiscard]] const std::string& root() const noexcept { return root_; }

    // Returns a handle id (1 and up) or a negative error code.
    [[nodiscard]] std::int32_t open(const std::string& guest_path, std::uint32_t flags);
    [[nodiscard]] std::int32_t close(std::int32_t handle);
    [[nodiscard]] std::int32_t read(std::int32_t handle, std::uint8_t* buffer, std::uint32_t count);
    [[nodiscard]] std::int32_t write(std::int32_t handle, const std::uint8_t* buffer, std::uint32_t count);
    [[nodiscard]] std::int32_t seek(std::int32_t handle, std::int32_t offset, std::uint32_t whence);
        [[nodiscard]] std::int32_t size(std::int32_t handle);

        // Directory handles share the id space with files, so a guest fd is unique
        // whichever call produced it.
        [[nodiscard]] std::int32_t dopen(const std::string& guest_path);
        // Returns 1 and fills the entry, 0 at the end of the directory, or a
        // negative error code.
        [[nodiscard]] std::int32_t dread(std::int32_t handle, VfsDirEntry& entry);
        [[nodiscard]] std::int32_t dclose(std::int32_t handle);

            [[nodiscard]] std::int32_t getstat(const std::string& guest_path, VfsStat& status);

            // Namespace changes. Each returns 0 or a negative error code, and every
            // one of them refuses a path that escapes the mount root.
            [[nodiscard]] std::int32_t make_directory(const std::string& guest_path);
            [[nodiscard]] std::int32_t remove_directory(const std::string& guest_path);
            [[nodiscard]] std::int32_t remove_file(const std::string& guest_path);
            [[nodiscard]] std::int32_t rename(const std::string& guest_path, const std::string& new_guest_path);

            // Space behind the mount, for the memory-stick devctl. A host path that
            // cannot be statvfs'd reports zero rather than a fabricated figure.
            [[nodiscard]] std::uint64_t free_bytes() const;
            [[nodiscard]] std::uint64_t total_bytes() const;

    [[nodiscard]] std::size_t open_handle_count() const noexcept { return handles_.size(); }

private:
    struct Handle {
        std::int32_t id{0};
        std::FILE* file{nullptr};
        bool writable{false};
        std::int64_t size{0};
    };

        struct DirHandle {
            std::int32_t id{0};
            std::vector<VfsDirEntry> entries{};
            std::size_t cursor{0};
        };

        [[nodiscard]] Handle* find(std::int32_t id);
        [[nodiscard]] DirHandle* find_dir(std::int32_t id);
    [[nodiscard]] const Handle* find(std::int32_t id) const;
        [[nodiscard]] bool resolve(const std::string& guest_path, std::string& host_path) const;

    std::string root_{};
        std::vector<Handle> handles_{};
        std::vector<DirHandle> directories_{};
    std::int32_t next_id_{1};
};

} // namespace vr::psp
