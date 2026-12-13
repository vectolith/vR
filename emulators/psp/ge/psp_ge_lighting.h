#pragma once

#include <cstdint>

namespace vr::psp {

// Light types use the hardware encoding written to LIGHTTYPE0-3.
enum class GeLightType : std::uint8_t { Directional = 0, Point = 1, Spot = 2, Unknown = 3 };

// One of the four GE lights. Position, direction, attenuation and the spot
// parameters arrive as 24-bit float registers; the three colours arrive as
// 0xRRGGBBAA words. Everything is stored linear-ish 0..1, no gamma handling.
struct GeLight {
    bool enabled{false};
    GeLightType type{GeLightType::Directional};
    float position[3]{0.0f, 0.0f, 0.0f};
    float direction[3]{0.0f, 0.0f, -1.0f};
    // Constant, linear and quadratic distance attenuation (LKA/LKB/LKC).
    float attenuation[3]{1.0f, 0.0f, 0.0f};
    float specular_exponent{0.0f};
    float spot_cutoff{0.0f};
    float ambient[3]{0.0f, 0.0f, 0.0f};
    float diffuse[3]{1.0f, 1.0f, 1.0f};
    float specular[3]{0.0f, 0.0f, 0.0f};
};

struct GeMaterial {
    float emissive[3]{0.0f, 0.0f, 0.0f};
    float ambient[3]{1.0f, 1.0f, 1.0f};
    float diffuse[3]{1.0f, 1.0f, 1.0f};
    float specular[3]{0.0f, 0.0f, 0.0f};
    float alpha{1.0f};
    float specular_coefficient{0.0f};
};

// Per-vertex lighting as the GE transform unit performs it: ambient, emissive,
// one diffuse term per enabled light, and a Blinn-Phong specular term using the
// light's LKS exponent scaled by MATERIALSPECULARCOEF.
struct GeLightingState {
    bool enabled{false};
    bool reverse_normal{false};
    bool two_sided{false};
    float ambient[3]{0.0f, 0.0f, 0.0f};
    float ambient_alpha{1.0f};
    std::uint32_t material_update{0};
    GeMaterial material{};
    GeLight lights[4]{};

    // Consumes a raw command word. Returns false for commands outside the
    // lighting/material register block so the caller can keep decoding.
    bool write_register(std::uint8_t command, std::uint32_t argument) noexcept;

    // Shades one vertex from its world-space position and normal, with the
    // camera position in world space for the specular term. The result is
    // 0xAARRGGBB with the material alpha.
    [[nodiscard]] std::uint32_t shade(const float world_position[3],
                                      const float world_normal[3],
                                      const float eye[3]) const noexcept;
};

// Light parameter register block, matching the hardware command ids.
inline constexpr std::uint8_t kLightPositionBase = 0x63; // LX/LY/LZ0-3
inline constexpr std::uint8_t kLightDirectionBase = 0x6F; // LDX/LDY/LDZ0-3
inline constexpr std::uint8_t kLightAttenuationBase = 0x7B; // LKA/LKB/LKC0-3
inline constexpr std::uint8_t kLightSpecularBase = 0x87; // LKS0-3
inline constexpr std::uint8_t kLightSpotBase = 0x8B; // LKO0-3
inline constexpr std::uint8_t kLightColorBase = 0x8F; // LAC/LDC/LSC0-3

} // namespace vr::psp
