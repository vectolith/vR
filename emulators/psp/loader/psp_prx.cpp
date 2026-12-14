#include "psp_prx.h"

#include "psp_kirk.h"

#include <cstring>
#include <vector>

namespace vr::psp {

namespace {

[[nodiscard]] std::uint32_t read_u32(std::span<const std::uint8_t> image, std::size_t offset) {
    std::uint32_t value = 0;
    std::memcpy(&value, image.data() + offset, sizeof(value));
    return value;
}

} // namespace

bool PspPrxLoader::parse_header(std::span<const std::uint8_t> image, PspPrxHeader& header) {
    header = PspPrxHeader{};
    if (image.size() < 0x30u) return false;
    if (read_u32(image, 0) != kPrxMagic) return false;
    header.elf_offset = read_u32(image, 0x24);
    header.elf_size = read_u32(image, 0x28);
    header.total_size = read_u32(image, 0x2C);
    if (header.elf_size == 0 || header.elf_offset < 0x30u) return false;
    if (header.elf_offset > image.size()) return false;
    if (header.elf_size > image.size() - header.elf_offset) return false;
    header.encrypted = read_u32(image, header.elf_offset) != kElfMagic;
    return true;
}

PspPrxStatus PspPrxLoader::load(std::span<const std::uint8_t> image, PspMemory& memory,
                                const PspElfModuleOptions& options,
                                std::span<const PspImportStub> stubs, PspPrxResult& result,
                                const PspKirkKeys* keys) const {
    result = PspPrxResult{};
    if (image.size() < 4u) return PspPrxStatus::InvalidArgument;

    std::vector<std::uint8_t> decrypted;
    std::span<const std::uint8_t> elf = image;
    const std::uint32_t magic = read_u32(image, 0);
    if (magic == kPrxMagic) {
        PspPrxHeader header{};
        if (!parse_header(image, header)) return PspPrxStatus::Truncated;
        result.header = header;
        if (header.encrypted) {
            if (keys == nullptr || !keys->valid) return PspPrxStatus::EncryptedElf;
            std::vector<std::uint8_t> plain;
            if (!PspKirk::decrypt_prx_body(image, header, *keys, plain)) {
                return PspPrxStatus::EncryptedElf;
            }
            if (plain.size() < 4u || read_u32(plain, 0) != kElfMagic) {
                return PspPrxStatus::EncryptedElf;
            }
            decrypted = std::move(plain);
            elf = std::span<const std::uint8_t>(decrypted);
        } else {
            elf = image.subspan(header.elf_offset, header.elf_size);
        }
    } else if (magic != kElfMagic) {
        return PspPrxStatus::NotPrx;
    }

    PspElfLoader loader;
    if (loader.load_module(elf, memory, options, stubs, result.module) != PspElfLoadStatus::Ok) {
        return PspPrxStatus::ElfLoadFailed;
    }
    return PspPrxStatus::Ok;
}

} // namespace vr::psp
