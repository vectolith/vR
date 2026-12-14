#include "psp_kirk.h"

#include <cstdlib>
#include <cstring>
#include <fstream>

namespace vr::psp {
namespace {

[[nodiscard]] constexpr std::uint8_t xtime(std::uint8_t value) noexcept {
    return static_cast<std::uint8_t>((value << 1) ^ ((value >> 7) * 0x1Bu));
}

[[nodiscard]] constexpr std::uint8_t rotl8(std::uint8_t value, int count) noexcept {
    return static_cast<std::uint8_t>((value << count) | (value >> (8 - count)));
}

// Multiplication in GF(2^8) modulo the AES polynomial.
[[nodiscard]] std::uint8_t gmul(std::uint8_t a, std::uint8_t b) noexcept {
    std::uint8_t product = 0;
    for (int bit = 0; bit < 8; ++bit) {
        if ((b & 1u) != 0u) product ^= a;
        a = xtime(a);
        b = static_cast<std::uint8_t>(b >> 1);
    }
    return product;
}

struct SBoxes {
    std::uint8_t forward[256]{};
    std::uint8_t inverse[256]{};
};

// The substitution tables are generated rather than typed out, so there is no
// transcription to get wrong: walk the multiplicative group and apply the
// affine transform.
[[nodiscard]] const SBoxes& sboxes() {
    static const SBoxes tables = [] {
        SBoxes result{};
        std::uint8_t p = 1;
        std::uint8_t q = 1;
        do {
            p = static_cast<std::uint8_t>(p ^ (p << 1) ^ ((p & 0x80u) != 0u ? 0x1Bu : 0x00u));
            q ^= static_cast<std::uint8_t>(q << 1);
            q ^= static_cast<std::uint8_t>(q << 2);
            q ^= static_cast<std::uint8_t>(q << 4);
            if ((q & 0x80u) != 0u) q ^= 0x09u;
            result.forward[p] = static_cast<std::uint8_t>(
                q ^ rotl8(q, 1) ^ rotl8(q, 2) ^ rotl8(q, 3) ^ rotl8(q, 4) ^ 0x63u);
        } while (p != 1);
        result.forward[0] = 0x63u;
        for (int i = 0; i < 256; ++i) {
            result.inverse[result.forward[i]] = static_cast<std::uint8_t>(i);
        }
        return result;
    }();
    return tables;
}

void expand_key(const std::uint8_t key[16], std::uint8_t round_keys[176]) {
    std::memcpy(round_keys, key, 16);
    std::uint8_t rcon = 1;
    for (int round = 1; round <= 10; ++round) {
        std::uint8_t previous[4];
        std::memcpy(previous, round_keys + (round * 16) - 4, 4);
        // Rotate, substitute, then mix in the round constant.
        const std::uint8_t temp = previous[0];
        previous[0] = sboxes().forward[previous[1]];
        previous[1] = sboxes().forward[previous[2]];
        previous[2] = sboxes().forward[previous[3]];
        previous[3] = sboxes().forward[temp];
        previous[0] ^= rcon;
        rcon = xtime(rcon);

        for (int word = 0; word < 4; ++word) {
            for (int byte = 0; byte < 4; ++byte) {
                const std::uint8_t source = word == 0
                                                ? previous[byte]
                                                : round_keys[round * 16 + (word - 1) * 4 + byte];
                round_keys[round * 16 + word * 4 + byte] =
                    static_cast<std::uint8_t>(round_keys[(round - 1) * 16 + word * 4 + byte] ^ source);
            }
        }
    }
}

void add_round_key(std::uint8_t state[16], const std::uint8_t* round_key) {
    for (int i = 0; i < 16; ++i) state[i] ^= round_key[i];
}

void sub_bytes(std::uint8_t state[16]) {
    for (int i = 0; i < 16; ++i) state[i] = sboxes().forward[state[i]];
}

void inv_sub_bytes(std::uint8_t state[16]) {
    for (int i = 0; i < 16; ++i) state[i] = sboxes().inverse[state[i]];
}

// State bytes are column-major: index = row + 4 * column.
void shift_rows(std::uint8_t state[16]) {
    std::uint8_t copy[16];
    std::memcpy(copy, state, 16);
    for (int row = 1; row < 4; ++row) {
        for (int column = 0; column < 4; ++column) {
            state[row + 4 * column] = copy[row + 4 * ((column + row) % 4)];
        }
    }
}

void inv_shift_rows(std::uint8_t state[16]) {
    std::uint8_t copy[16];
    std::memcpy(copy, state, 16);
    for (int row = 1; row < 4; ++row) {
        for (int column = 0; column < 4; ++column) {
            state[row + 4 * column] = copy[row + 4 * ((column + 4 - row) % 4)];
        }
    }
}

void mix_columns(std::uint8_t state[16]) {
    for (int column = 0; column < 4; ++column) {
        std::uint8_t* c = state + 4 * column;
        const std::uint8_t a0 = c[0], a1 = c[1], a2 = c[2], a3 = c[3];
        c[0] = static_cast<std::uint8_t>(gmul(a0, 2) ^ gmul(a1, 3) ^ a2 ^ a3);
        c[1] = static_cast<std::uint8_t>(a0 ^ gmul(a1, 2) ^ gmul(a2, 3) ^ a3);
        c[2] = static_cast<std::uint8_t>(a0 ^ a1 ^ gmul(a2, 2) ^ gmul(a3, 3));
        c[3] = static_cast<std::uint8_t>(gmul(a0, 3) ^ a1 ^ a2 ^ gmul(a3, 2));
    }
}

void inv_mix_columns(std::uint8_t state[16]) {
    for (int column = 0; column < 4; ++column) {
        std::uint8_t* c = state + 4 * column;
        const std::uint8_t a0 = c[0], a1 = c[1], a2 = c[2], a3 = c[3];
        c[0] = static_cast<std::uint8_t>(gmul(a0, 14) ^ gmul(a1, 11) ^ gmul(a2, 13) ^ gmul(a3, 9));
        c[1] = static_cast<std::uint8_t>(gmul(a0, 9) ^ gmul(a1, 14) ^ gmul(a2, 11) ^ gmul(a3, 13));
        c[2] = static_cast<std::uint8_t>(gmul(a0, 13) ^ gmul(a1, 9) ^ gmul(a2, 14) ^ gmul(a3, 11));
        c[3] = static_cast<std::uint8_t>(gmul(a0, 11) ^ gmul(a1, 13) ^ gmul(a2, 9) ^ gmul(a3, 14));
    }
}

[[nodiscard]] int hex_digit(char value) noexcept {
    if (value >= '0' && value <= '9') return value - '0';
    if (value >= 'a' && value <= 'f') return value - 'a' + 10;
    if (value >= 'A' && value <= 'F') return value - 'A' + 10;
    return -1;
}

[[nodiscard]] bool parse_hex16(const std::string& text, std::array<std::uint8_t, 16>& out) {
    if (text.size() != 32) return false;
    for (std::size_t i = 0; i < 16; ++i) {
        const int high = hex_digit(text[i * 2]);
        const int low = hex_digit(text[i * 2 + 1]);
        if (high < 0 || low < 0) return false;
        out[i] = static_cast<std::uint8_t>((high << 4) | low);
    }
    return true;
}

} // namespace

bool PspKirk::load_keys(const std::filesystem::path& path, PspKirkKeys& keys, std::string* error) {
    keys = PspKirkKeys{};
    std::ifstream file(path);
    if (!file) {
        if (error != nullptr) *error = "cannot open " + path.string();
        return false;
    }

    PspKirkKeys parsed{};
    bool have_key = false;
    bool have_iv = false;
    std::string line;
    while (std::getline(file, line)) {
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
        const std::size_t equals = line.find('=');
        if (equals == std::string::npos) continue;
        const std::string name = line.substr(0, equals);
        const std::string value = line.substr(equals + 1);
        if (name == "key") {
            have_key = parse_hex16(value, parsed.key);
        } else if (name == "iv") {
            have_iv = parse_hex16(value, parsed.iv);
        }
    }

    if (!have_key || !have_iv) {
        if (error != nullptr) *error = "expected key= and iv= lines of 32 hex digits";
        return false;
    }
    parsed.valid = true;
    keys = parsed;
    return true;
}

bool PspKirk::load_keys_from_environment(PspKirkKeys& keys, std::string* error) {
    keys = PspKirkKeys{};
    const char* path = std::getenv("VR_KIRK_KEYS");
    if (path == nullptr || *path == '\0') {
        if (error != nullptr) *error = "VR_KIRK_KEYS is not set";
        return false;
    }
    return load_keys(std::filesystem::path(path), keys, error);
}

void PspKirk::aes128_encrypt_block(const std::uint8_t in[16], const std::uint8_t key[16],
                                   std::uint8_t out[16]) {
    std::uint8_t round_keys[176];
    expand_key(key, round_keys);
    std::uint8_t state[16];
    std::memcpy(state, in, 16);
    add_round_key(state, round_keys);
    for (int round = 1; round < 10; ++round) {
        sub_bytes(state);
        shift_rows(state);
        mix_columns(state);
        add_round_key(state, round_keys + round * 16);
    }
    sub_bytes(state);
    shift_rows(state);
    add_round_key(state, round_keys + 160);
    std::memcpy(out, state, 16);
}

void PspKirk::aes128_decrypt_block(const std::uint8_t in[16], const std::uint8_t key[16],
                                   std::uint8_t out[16]) {
    std::uint8_t round_keys[176];
    expand_key(key, round_keys);
    std::uint8_t state[16];
    std::memcpy(state, in, 16);
    add_round_key(state, round_keys + 160);
    for (int round = 9; round >= 1; --round) {
        inv_shift_rows(state);
        inv_sub_bytes(state);
        add_round_key(state, round_keys + round * 16);
        inv_mix_columns(state);
    }
    inv_shift_rows(state);
    inv_sub_bytes(state);
    add_round_key(state, round_keys);
    std::memcpy(out, state, 16);
}

bool PspKirk::aes_cbc_decrypt(std::span<const std::uint8_t> input, const PspKirkKeys& keys,
                              std::vector<std::uint8_t>& output) {
    if (!keys.valid || input.empty() || input.size() % 16u != 0u) return false;
    output.assign(input.size(), 0);

    std::uint8_t chain[16];
    std::memcpy(chain, keys.iv.data(), 16);
    for (std::size_t block = 0; block < input.size(); block += 16) {
        std::uint8_t plain[16];
        aes128_decrypt_block(input.data() + block, keys.key.data(), plain);
        for (int i = 0; i < 16; ++i) {
            plain[i] = static_cast<std::uint8_t>(plain[i] ^ chain[i]);
            chain[i] = input[block + static_cast<std::size_t>(i)];
        }
        std::memcpy(output.data() + block, plain, 16);
    }
    return true;
}

bool PspKirk::aes_cbc_encrypt(std::span<const std::uint8_t> input, const PspKirkKeys& keys,
                              std::vector<std::uint8_t>& output) {
    if (!keys.valid || input.empty() || input.size() % 16u != 0u) return false;
    output.assign(input.size(), 0);

    std::uint8_t chain[16];
    std::memcpy(chain, keys.iv.data(), 16);
    for (std::size_t block = 0; block < input.size(); block += 16) {
        std::uint8_t plain[16];
        for (int i = 0; i < 16; ++i) plain[i] = static_cast<std::uint8_t>(input[block + static_cast<std::size_t>(i)] ^ chain[i]);
        std::uint8_t cipher[16];
        aes128_encrypt_block(plain, keys.key.data(), cipher);
        std::memcpy(output.data() + block, cipher, 16);
        std::memcpy(chain, cipher, 16);
    }
    return true;
}

bool PspKirk::decrypt_prx_body(std::span<const std::uint8_t> image, const PspPrxHeader& header,
                               const PspKirkKeys& keys, std::vector<std::uint8_t>& output) {
    if (!keys.valid) return false;
    if (header.elf_offset > image.size()) return false;
    if (header.elf_size > image.size() - header.elf_offset) return false;
    const std::span<const std::uint8_t> body = image.subspan(header.elf_offset, header.elf_size);
    return aes_cbc_decrypt(body, keys, output);
}

} // namespace vr::psp
