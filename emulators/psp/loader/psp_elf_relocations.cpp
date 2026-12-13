#include "psp_elf_relocations.h"

#include <algorithm>
#include <vector>

namespace vr::psp {
namespace {

constexpr std::uint32_t kTypeNone = 0;
constexpr std::uint32_t kType16 = 1;
constexpr std::uint32_t kType32 = 2;
constexpr std::uint32_t kType26 = 3;
constexpr std::uint32_t kTypeHi16 = 4;
constexpr std::uint32_t kTypeLo16 = 5;
constexpr std::uint32_t kTypeGprel16 = 6;

// Addends on Allegrex are signed: the low half of a lui/addiu pair holds a
// sign-extended 16-bit value, not an unsigned one.
[[nodiscard]] std::int32_t signed_low16(std::uint32_t value) noexcept {
    return static_cast<std::int32_t>(static_cast<std::int16_t>(value & 0xFFFFu));
}

[[nodiscard]] std::uint32_t addend_for(
    const PspSegmentBases& segments, std::uint32_t info) noexcept {
    const auto index = PspSegmentBases::relative(info);
    if (index >= kMaxRelocationSegments || !segments.loaded[index]) return 0u;
    return segments.vaddr[index] + segments.addend[index];
}

// Finds the LO16 (or the R_MIPS_16 shortcut some games use) that pairs with the
// HI16 at index from, ignoring HI16 entries in between as the ABI requires.
[[nodiscard]] std::size_t find_lo_partner(
    const PspSegmentBases& segments,
    std::span<const PspRelocationEntry> relocations,
    std::size_t from) {
    for (std::size_t index = from + 1; index < relocations.size(); ++index) {
        const auto type = PspSegmentBases::type(relocations[index].info);
        if (type == kTypeHi16) continue;
        const auto readwrite = PspSegmentBases::readwrite(relocations[index].info);
        if (readwrite >= kMaxRelocationSegments || !segments.loaded[readwrite]) continue;
        if (type == kTypeLo16 || type == kType16) return index;
        return relocations.size();
    }
    return relocations.size();
}

} // namespace

PspRelocationResult apply_relocations(
    const PspSegmentBases& segments,
    std::span<const PspRelocationEntry> relocations,
    PspMemory& memory) {
    PspRelocationResult result;
    if (relocations.empty()) return result;

    // Pass one: read every instruction before any write, so a relocation whose
    // target overlaps another one still sees the linked image.
    std::vector<std::uint32_t> original(relocations.size(), 0u);
    std::vector<bool> readable(relocations.size(), false);

    for (std::size_t index = 0; index < relocations.size(); ++index) {
        const auto info = relocations[index].info;
        const auto type = PspSegmentBases::type(info);
        const auto readwrite = PspSegmentBases::readwrite(info);
        if (type == kTypeNone) continue;
        if (readwrite >= kMaxRelocationSegments || !segments.loaded[readwrite]) continue;

        const std::uint32_t address = segments.vaddr[readwrite] + relocations[index].offset;
        std::uint32_t value = 0;
        if (!memory.read_u32(address, value)) continue;
        original[index] = value;
        readable[index] = true;
    }

    for (std::size_t index = 0; index < relocations.size(); ++index) {
        const auto info = relocations[index].info;
        const auto type = PspSegmentBases::type(info);
        const auto readwrite = PspSegmentBases::readwrite(info);

        if (type == kTypeNone) continue;
        if (readwrite >= kMaxRelocationSegments || !segments.loaded[readwrite] ||
            !readable[index]) {
            ++result.skipped;
            continue;
        }

        const std::uint32_t address = segments.vaddr[readwrite] + relocations[index].offset;
        const std::uint32_t addend = addend_for(segments, info);
        std::uint32_t op = original[index];

        switch (type) {
        case kType32:
            op += addend;
            break;

        case kType26:
            // j / jal: the 26-bit field is a word index into the current 256 MiB.
            op = (op & 0xFC000000u) | (((op & 0x03FFFFFFu) + (addend >> 2u)) & 0x03FFFFFFu);
            break;

        case kTypeHi16: {
            const auto partner = find_lo_partner(segments, relocations, index);
            if (partner >= relocations.size()) {
                // Never guess at the lui of a lui/addiu pair we cannot resolve.
                ++result.unpaired_hi16;
                continue;
            }
            const std::uint32_t low_op = original[partner];
            std::uint32_t combined = (op & 0xFFFFu) << 16u;
            combined = static_cast<std::uint32_t>(
                static_cast<std::int64_t>(combined) + signed_low16(low_op) +
                static_cast<std::int64_t>(addend));
            const std::uint32_t high = ((combined + 0x8000u) >> 16u) & 0xFFFFu;
            op = (op & 0xFFFF0000u) | high;
            break;
        }

        case kTypeLo16:
        case kType16: {
            const std::uint32_t low =
                static_cast<std::uint32_t>(
                    static_cast<std::int64_t>(op & 0xFFFFu) +
                    static_cast<std::int64_t>(addend)) & 0xFFFFu;
            op = (op & 0xFFFF0000u) | low;
            break;
        }

        case kTypeGprel16:
            // $gp-relative immediates are resolved at link time on this target.
            continue;

        default:
            ++result.unknown_type;
            continue;
        }

        if (!memory.write_u32(address, op)) {
            ++result.skipped;
            continue;
        }
        ++result.applied;
    }

    return result;
}

} // namespace vr::psp
