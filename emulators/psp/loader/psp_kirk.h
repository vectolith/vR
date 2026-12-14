#pragma once

#include "psp_prx.h"

#include <array>
#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <vector>

namespace vr::psp {

// AES-128 key material for an encrypted ELF body. vR does not ship console key
// material; the emulator owner supplies it in a small text file:
//
//   key=00112233445566778899aabbccddeeff
//   iv=000102030405060708090a0b0c0d0e0f
//
// load_keys() reads that file. Without it an encrypted PRX is reported as
// EncryptedElf, exactly as before.
struct PspKirkKeys {
    std::array<std::uint8_t, 16> key{};
    std::array<std::uint8_t, 16> iv{};
    bool valid{false};
};

class PspKirk {
public:
    [[nodiscard]] static bool load_keys(const std::filesystem::path& path, PspKirkKeys& keys,
                                       std::string* error = nullptr);

    // Convenience for the launchers: reads the file named by VR_KIRK_KEYS and
    // leaves `keys` invalid when the variable is unset or the file is unusable.
    [[nodiscard]] static bool load_keys_from_environment(PspKirkKeys& keys,
                                                        std::string* error = nullptr);

    // AES-128 in CBC mode. Both directions are implemented so a caller can
    // verify the cipher against its own encrypted image.
    [[nodiscard]] static bool aes_cbc_decrypt(std::span<const std::uint8_t> input,
                                             const PspKirkKeys& keys,
                                             std::vector<std::uint8_t>& output);
    [[nodiscard]] static bool aes_cbc_encrypt(std::span<const std::uint8_t> input,
                                             const PspKirkKeys& keys,
                                             std::vector<std::uint8_t>& output);

    // Single-block primitives, exposed because the block tests pin them against
    // the published FIPS-197 vectors.
    static void aes128_encrypt_block(const std::uint8_t in[16], const std::uint8_t key[16],
                                     std::uint8_t out[16]);
    static void aes128_decrypt_block(const std::uint8_t in[16], const std::uint8_t key[16],
                                     std::uint8_t out[16]);

    // Decrypts the ELF payload of a "~PSP" container. Output is the plaintext
    // body with the same length as the ciphertext.
    [[nodiscard]] static bool decrypt_prx_body(std::span<const std::uint8_t> image,
                                               const PspPrxHeader& header, const PspKirkKeys& keys,
                                               std::vector<std::uint8_t>& output);
};

} // namespace vr::psp
