#include "psp_ge_lighting.h"

#include <cmath>

#include "psp_ge_registers.h"

namespace vr::psp {
namespace {

[[nodiscard]] float clamp01(float value) noexcept {
    if (value < 0.0f) return 0.0f;
    if (value > 1.0f) return 1.0f;
    return value;
}

[[nodiscard]] float dot3(const float a[3], const float b[3]) noexcept {
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

[[nodiscard]] bool normalize3(const float in[3], float out[3]) noexcept {
    const float length = std::sqrt(dot3(in, in));
    if (length <= 0.0f) return false;
    out[0] = in[0] / length;
    out[1] = in[1] / length;
    out[2] = in[2] / length;
    return true;
}

[[nodiscard]] float channel8(std::uint32_t argb, int shift) noexcept {
    return static_cast<float>((argb >> shift) & 0xFFu) / 255.0f;
}

[[nodiscard]] std::uint32_t pack_color(float r, float g, float b, float a) noexcept {
    const auto to8 = [](float value) {
        return static_cast<std::uint32_t>(clamp01(value) * 255.0f + 0.5f);
    };
    return (to8(a) << 24) | (to8(r) << 16) | (to8(g) << 8) | to8(b);
}

// Splits a raw light command id into its light index and component slot, e.g.
// 0x6F..0x7A is direction, three components per light.
struct LightSlot {
    int light{0};
    int component{0};
    bool valid{false};
};

[[nodiscard]] LightSlot feature_slot(std::uint8_t command, std::uint8_t base, int stride) noexcept {
    LightSlot slot;
    if (command < base) return slot;
    const int offset = static_cast<int>(command) - static_cast<int>(base);
    if (offset >= stride * 4) return slot;
    slot.light = offset / stride;
    slot.component = offset % stride;
    slot.valid = true;
    return slot;
}

} // namespace

bool GeLightingState::write_register(std::uint8_t command, std::uint32_t argument) noexcept {
    switch (command) {
    case 0x17: // LIGHTINGENABLE
        enabled = argument != 0;
        return true;
    case 0x18: case 0x19: case 0x1A: case 0x1B: // LIGHTENABLE0-3
        lights[command - 0x18].enabled = argument != 0;
        return true;
    case 0x51: // REVERSENORMAL
        reverse_normal = argument != 0;
        return true;
    case 0x53: // MATERIALUPDATE selects which material colours the next writes set
        material_update = argument & 0xFu;
        return true;
    case 0x54: // MATERIALEMISSIVE
        if ((material_update & 1u) != 0) {
            material.emissive[0] = channel8(argument, 16);
            material.emissive[1] = channel8(argument, 8);
            material.emissive[2] = channel8(argument, 0);
        }
        return true;
    case 0x55: // MATERIALAMBIENT
        if ((material_update & 2u) != 0) {
            material.ambient[0] = channel8(argument, 16);
            material.ambient[1] = channel8(argument, 8);
            material.ambient[2] = channel8(argument, 0);
        }
        return true;
    case 0x56: // MATERIALDIFFUSE
        if ((material_update & 4u) != 0) {
            material.diffuse[0] = channel8(argument, 16);
            material.diffuse[1] = channel8(argument, 8);
            material.diffuse[2] = channel8(argument, 0);
        }
        return true;
    case 0x57: // MATERIALSPECULAR
        if ((material_update & 8u) != 0) {
            material.specular[0] = channel8(argument, 16);
            material.specular[1] = channel8(argument, 8);
            material.specular[2] = channel8(argument, 0);
        }
        return true;
    case 0x58: // MATERIALALPHA
        material.alpha = channel8(argument, 24);
        return true;
    case 0x5B: // MATERIALSPECULARCOEF
        material.specular_coefficient = ge_float24(argument & 0xFFFFFFu);
        return true;
    case 0x5C: // AMBIENTCOLOR
        ambient[0] = channel8(argument, 16);
        ambient[1] = channel8(argument, 8);
        ambient[2] = channel8(argument, 0);
        return true;
    case 0x5D: // AMBIENTALPHA
        ambient_alpha = channel8(argument, 24);
        return true;
    case 0x5E: // LIGHTMODE, bit 0 selects two-sided lighting
        two_sided = (argument & 1u) != 0;
        return true;
    default:
        break;
    }

    if (command >= 0x5F && command <= 0x62) { // LIGHTTYPE0-3
        const auto type = static_cast<GeLightType>(argument & 0x3u);
        lights[command - 0x5F].type = type;
        return true;
    }

    if (const LightSlot slot = feature_slot(command, kLightPositionBase, 3); slot.valid) {
        lights[slot.light].position[slot.component] = ge_float24(argument & 0xFFFFFFu);
        return true;
    }
    if (const LightSlot slot = feature_slot(command, kLightDirectionBase, 3); slot.valid) {
        lights[slot.light].direction[slot.component] = ge_float24(argument & 0xFFFFFFu);
        return true;
    }
    if (const LightSlot slot = feature_slot(command, kLightAttenuationBase, 3); slot.valid) {
        lights[slot.light].attenuation[slot.component] = ge_float24(argument & 0xFFFFFFu);
        return true;
    }
    if (feature_slot(command, kLightSpecularBase, 1).valid) {
        const LightSlot slot = feature_slot(command, kLightSpecularBase, 1);
        lights[slot.light].specular_exponent = ge_float24(argument & 0xFFFFFFu);
        return true;
    }
    if (feature_slot(command, kLightSpotBase, 1).valid) {
        const LightSlot slot = feature_slot(command, kLightSpotBase, 1);
        lights[slot.light].spot_cutoff = ge_float24(argument & 0xFFFFFFu);
        return true;
    }
    if (const LightSlot slot = feature_slot(command, kLightColorBase, 3); slot.valid) {
        GeLight& light = lights[slot.light];
        float* target = slot.component == 0 ? light.ambient : (slot.component == 1 ? light.diffuse : light.specular);
        target[0] = channel8(argument, 16);
        target[1] = channel8(argument, 8);
        target[2] = channel8(argument, 0);
        return true;
    }

    return false;
}

std::uint32_t GeLightingState::shade(const float world_position[3],
                                     const float world_normal[3],
                                     const float eye[3]) const noexcept {
    float normal[3]{0.0f, 0.0f, 1.0f};
    if (!normalize3(world_normal, normal)) {
        normal[0] = 0.0f;
        normal[1] = 0.0f;
        normal[2] = 1.0f;
    }
    if (reverse_normal) {
        normal[0] = -normal[0];
        normal[1] = -normal[1];
        normal[2] = -normal[2];
    }

    float rgb[3]{
        material.emissive[0] + ambient[0] * material.ambient[0],
        material.emissive[1] + ambient[1] * material.ambient[1],
        material.emissive[2] + ambient[2] * material.ambient[2],
    };

    // Direction from the surface to the camera, for the specular term.
    float to_eye[3]{0.0f, 0.0f, 1.0f};
    bool have_eye = false;
    if (eye != nullptr) {
        const float to_eye_raw[3]{
            eye[0] - world_position[0],
            eye[1] - world_position[1],
            eye[2] - world_position[2],
        };
        have_eye = normalize3(to_eye_raw, to_eye);
    }

    for (const GeLight& light : lights) {
        if (!light.enabled) continue;

        float to_light[3]{0.0f, 0.0f, 1.0f};
        float attenuation = 1.0f;
        float spot = 1.0f;

        if (light.type == GeLightType::Directional) {
            float direction[3]{0.0f, 0.0f, -1.0f};
            if (!normalize3(light.direction, direction)) continue;
            to_light[0] = -direction[0];
            to_light[1] = -direction[1];
            to_light[2] = -direction[2];
        } else {
            float offset[3]{
                light.position[0] - world_position[0],
                light.position[1] - world_position[1],
                light.position[2] - world_position[2],
            };
            const float distance = std::sqrt(dot3(offset, offset));
            if (distance <= 0.0f) continue;
            to_light[0] = offset[0] / distance;
            to_light[1] = offset[1] / distance;
            to_light[2] = offset[2] / distance;

            const float denominator = light.attenuation[0] + light.attenuation[1] * distance +
                                      light.attenuation[2] * distance * distance;
            attenuation = denominator > 0.0f ? 1.0f / denominator : 0.0f;

            if (light.type == GeLightType::Spot) {
                float axis[3]{0.0f, 0.0f, -1.0f};
                if (!normalize3(light.direction, axis)) continue;
                // The direction vector points out of the light, so the cosine of the
                // angle between the spot axis and the surface direction is -dot.
                const float cosine = clamp01(-dot3(axis, to_light));
                if (cosine < light.spot_cutoff) continue;
                const float exponent = light.specular_exponent > 0.0f ? light.specular_exponent : 1.0f;
                spot = std::pow(cosine, exponent);
            }
        }

        float diffuse = dot3(normal, to_light);
        if (two_sided && diffuse < 0.0f) {
            diffuse = -diffuse;
        }
        if (diffuse < 0.0f) diffuse = 0.0f;

        const float weight = attenuation * spot;
        for (int channel = 0; channel < 3; ++channel) {
            rgb[channel] += weight * (light.ambient[channel] * material.ambient[channel] +
                                      light.diffuse[channel] * material.diffuse[channel] * diffuse);
        }

        // Specular: Blinn-Phong against the half vector, with LKS as the exponent
        // and MATERIALSPECULARCOEF as the intensity multiplier. A light without an
        // exponent contributes no highlight, which is how the register is used.
        if (have_eye && light.specular_exponent > 0.0f && material.specular_coefficient > 0.0f) {
            float halfway[3]{
                to_light[0] + to_eye[0],
                to_light[1] + to_eye[1],
                to_light[2] + to_eye[2],
            };
            float half_normal[3]{0.0f, 0.0f, 1.0f};
            if (normalize3(halfway, half_normal)) {
                float cosine = dot3(normal, half_normal);
                if (two_sided && cosine < 0.0f) cosine = -cosine;
                if (cosine > 0.0f) {
                    const float highlight =
                        std::pow(cosine, light.specular_exponent) * material.specular_coefficient * weight;
                    for (int channel = 0; channel < 3; ++channel) {
                        rgb[channel] += light.specular[channel] * material.specular[channel] * highlight;
                    }
                }
            }
        }
    }

    return pack_color(rgb[0], rgb[1], rgb[2], material.alpha);
}

} // namespace vr::psp
