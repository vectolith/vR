// The Kirk engine is pinned against published vectors, so the cipher is not
// self-referential: FIPS-197 pins a single block, and the NIST SP 800-38A
// vector pins the CBC chaining, including how the IV is consumed.

#include "psp_kirk.h"
#include "psp_prx.h"

#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <vector>

using namespace vr::psp;

namespace {

int failures = 0;

void expect(bool condition, const char* what) {
    if (condition) {
        std::printf("ok   %s\n", what);
        return;
    }
    ++failures;
    std::printf("FAIL %s\n", what);
}

std::array<std::uint8_t, 16> bytes16(const char* hex) {
    std::array<std::uint8_t, 16> out{};
    for (std::size_t i = 0; i < 16; ++i) {
        const auto digit = [](char c) {
            return static_cast<std::uint8_t>(c <= '9' ? c - '0' : (c | 0x20) - 'a' + 10);
        };
        out[i] = static_cast<std::uint8_t>((digit(hex[i * 2]) << 4) | digit(hex[i * 2 + 1]));
    }
    return out;
}

std::vector<std::uint8_t> bytes(const char* hex, std::size_t count) {
    std::vector<std::uint8_t> out(count, 0);
    for (std::size_t i = 0; i < count; ++i) {
        const auto digit = [](char c) {
            return static_cast<std::uint8_t>(c <= '9' ? c - '0' : (c | 0x20) - 'a' + 10);
        };
        out[i] = static_cast<std::uint8_t>((digit(hex[i * 2]) << 4) | digit(hex[i * 2 + 1]));
    }
    return out;
}

bool same(const std::uint8_t* a, const std::uint8_t* b, std::size_t count) {
    return std::memcmp(a, b, count) == 0;
}

} // namespace

int main() {
    {
        // FIPS-197 appendix C.1: one AES-128 block in each direction.
        const auto key = bytes16("000102030405060708090a0b0c0d0e0f");
        const auto plain = bytes16("00112233445566778899aabbccddeeff");
        const auto cipher = bytes16("69c4e0d86a7b0430d8cdb78070b4c55a");

        std::uint8_t out[16];
        PspKirk::aes128_encrypt_block(plain.data(), key.data(), out);
        expect(same(out, cipher.data(), 16), "fips-197 single block encrypts");
        PspKirk::aes128_decrypt_block(cipher.data(), key.data(), out);
        expect(same(out, plain.data(), 16), "fips-197 single block decrypts");
    }

    {
        // NIST SP 800-38A F.2.2: the first CBC block of the AES-128 example.
        PspKirkKeys keys;
        keys.key = bytes16("2b7e151628aed2a6abf7158809cf4f3c");
        keys.iv = bytes16("000102030405060708090a0b0c0d0e0f");
        keys.valid = true;

        const auto cipher = bytes("7649abac8119b246cee98e9b12e9197d", 16);
        const auto plain = bytes("6bc1bee22e409f96e93d7e117393172a", 16);

        std::vector<std::uint8_t> decrypted;
        expect(PspKirk::aes_cbc_decrypt(cipher, keys, decrypted), "cbc decrypt runs");
        expect(decrypted.size() == 16, "cbc keeps the block count");
        expect(same(decrypted.data(), plain.data(), 16), "nist sp 800-38a cbc block decrypts");

        std::vector<std::uint8_t> encrypted;
        expect(PspKirk::aes_cbc_encrypt(plain, keys, encrypted), "cbc encrypt runs");
        expect(same(encrypted.data(), cipher.data(), 16), "nist sp 800-38a cbc block encrypts");
    }

    {
        // A four-block round trip, to exercise the chaining past the first block.
        PspKirkKeys keys;
        keys.key = bytes16("2b7e151628aed2a6abf7158809cf4f3c");
        keys.iv = bytes16("000102030405060708090a0b0c0d0e0f");
        keys.valid = true;

        std::vector<std::uint8_t> input(64);
        for (std::size_t i = 0; i < input.size(); ++i) input[i] = static_cast<std::uint8_t>(i * 7u + 3u);

        std::vector<std::uint8_t> cipher;
        std::vector<std::uint8_t> back;
        expect(PspKirk::aes_cbc_encrypt(input, keys, cipher), "round trip encrypts");
        expect(PspKirk::aes_cbc_decrypt(cipher, keys, back), "round trip decrypts");
        expect(back == input, "round trip returns the input");
        expect(cipher != input, "ciphertext differs from plaintext");
    }

    {
        // Mislabelled key material is refused rather than filled with zeros.
        PspKirkKeys keys;
        std::vector<std::uint8_t> out;
        expect(!PspKirk::aes_cbc_decrypt(std::vector<std::uint8_t>(16, 0), keys, out),
               "an unset key refuses to decrypt");
    }

    {
        // The key file is two hex lines, and a malformed file is rejected.
        const std::filesystem::path path = std::filesystem::temp_directory_path() / "vr_kirk_test_keys.txt";
        {
            std::ofstream file(path);
            file << "key=00112233445566778899aabbccddeeff\n";
            file << "iv=0f0e0d0c0b0a09080706050403020100\n";
        }
        PspKirkKeys keys;
        std::string error;
        expect(PspKirk::load_keys(path, keys, &error), "key file loads");
        expect(keys.valid, "loaded keys are marked valid");
        expect(keys.key[0] == 0x00 && keys.key[15] == 0xFF, "key bytes parse in order");
        expect(keys.iv[0] == 0x0F && keys.iv[15] == 0x00, "iv bytes parse in order");

        {
            std::ofstream file(path);
            file << "key=nothex\n";
        }
        PspKirkKeys broken;
        expect(!PspKirk::load_keys(path, broken, &error), "a malformed key file is rejected");
        expect(!broken.valid, "a rejected file leaves no keys");

        std::error_code ignored;
        std::filesystem::remove(path, ignored);
    }

    {
        // A "~PSP" container whose body is AES-CBC ciphertext: the body decrypts
        // through the container header, and the plaintext is checked.
        PspKirkKeys keys;
        keys.key = bytes16("000102030405060708090a0b0c0d0e0f");
        keys.iv = bytes16("101112131415161718191a1b1c1d1e1f");
        keys.valid = true;

        std::vector<std::uint8_t> plain(64, 0);
        plain[0] = 0x7F;
        plain[1] = 'E';
        plain[2] = 'L';
        plain[3] = 'F';
        for (std::size_t i = 4; i < plain.size(); ++i) plain[i] = static_cast<std::uint8_t>(i);

        std::vector<std::uint8_t> cipher;
        expect(PspKirk::aes_cbc_encrypt(plain, keys, cipher), "container body encrypts");

        std::vector<std::uint8_t> image(0x30 + cipher.size(), 0);
        image[0] = 0x7E;
        image[1] = 'P';
        image[2] = 'S';
        image[3] = 'P';
        const auto put = [&image](std::size_t offset, std::uint32_t value) {
            std::memcpy(image.data() + offset, &value, 4);
        };
        put(0x24, 0x30u);
        put(0x28, static_cast<std::uint32_t>(cipher.size()));
        put(0x2C, static_cast<std::uint32_t>(image.size()));
        std::memcpy(image.data() + 0x30, cipher.data(), cipher.size());

        PspPrxHeader header{};
        expect(PspPrxLoader::parse_header(image, header), "container header parses");
        expect(header.encrypted, "the container is flagged encrypted");

        std::vector<std::uint8_t> body;
        expect(PspKirk::decrypt_prx_body(image, header, keys, body), "container body decrypts");
        expect(body == plain, "decrypted body matches the plaintext");
    }

    if (failures == 0) {
        std::printf("All Kirk tests passed\n");
        return 0;
    }
    std::printf("%d Kirk failure(s)\n", failures);
    return 1;
}
