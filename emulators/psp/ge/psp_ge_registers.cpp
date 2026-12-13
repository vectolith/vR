#include "psp_ge_registers.h"

#include <cmath>

namespace vr::psp {
namespace {

[[nodiscard]] std::uint32_t expand5(std::uint32_t value) {
    return (value << 3) | (value >> 2);
}

[[nodiscard]] std::uint32_t expand6(std::uint32_t value) {
    return (value << 2) | (value >> 4);
}

} // namespace

float ge_float24(std::uint32_t bits) noexcept {
    const std::uint32_t sign = (bits >> 23) & 1u;
    const std::uint32_t exponent = (bits >> 16) & 0x7Fu;
    const std::uint32_t mantissa = bits & 0xFFFFu;

    if (exponent == 0 && mantissa == 0) return 0.0f;
    if (exponent == 0x7Fu) return 0.0f; // Inf/NaN do not occur in valid streams.

    const float magnitude = std::ldexp(1.0f + static_cast<float>(mantissa) / 65536.0f,
                                       static_cast<int>(exponent) - 63);
    return sign != 0 ? -magnitude : magnitude;
}

std::uint32_t ge_decode_color(std::uint32_t raw, GePixelFormat format) noexcept {
    switch (format) {
    case GePixelFormat::Rgb565: {
        const std::uint32_t r = expand5((raw >> 11) & 0x1Fu);
        const std::uint32_t g = expand6((raw >> 5) & 0x3Fu);
        const std::uint32_t b = expand5(raw & 0x1Fu);
        return 0xFF000000u | (r << 16) | (g << 8) | b;
    }
    case GePixelFormat::Rgba5551: {
        const std::uint32_t r = expand5((raw >> 11) & 0x1Fu);
        const std::uint32_t g = expand5((raw >> 6) & 0x1Fu);
        const std::uint32_t b = expand5((raw >> 1) & 0x1Fu);
        const std::uint32_t a = (raw & 1u) != 0 ? 0xFFu : 0x00u;
        return (a << 24) | (r << 16) | (g << 8) | b;
    }
    case GePixelFormat::Rgba4444: {
        const std::uint32_t r = (raw >> 12) & 0xFu;
        const std::uint32_t g = (raw >> 8) & 0xFu;
        const std::uint32_t b = (raw >> 4) & 0xFu;
        const std::uint32_t a = raw & 0xFu;
        return ((a * 17u) << 24) | ((r * 17u) << 16) | ((g * 17u) << 8) | (b * 17u);
    }
    case GePixelFormat::Rgba8888:
    default:
        return raw & 0xFFFFFFFFu;
    }
}

std::uint32_t ge_encode_color(std::uint32_t argb, GePixelFormat format) noexcept {
    const std::uint32_t r = (argb >> 16) & 0xFFu;
    const std::uint32_t g = (argb >> 8) & 0xFFu;
    const std::uint32_t b = argb & 0xFFu;
    const std::uint32_t a = (argb >> 24) & 0xFFu;

    switch (format) {
    case GePixelFormat::Rgb565:
        return ((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3);
    case GePixelFormat::Rgba5551:
        return ((r >> 3) << 11) | ((g >> 3) << 6) | ((b >> 3) << 1) | (a >= 0x80u ? 1u : 0u);
    case GePixelFormat::Rgba4444:
        return ((r >> 4) << 12) | ((g >> 4) << 8) | ((b >> 4) << 4) | (a >> 4);
    case GePixelFormat::Rgba8888:
    default:
        return argb & 0xFFFFFFFFu;
    }
}

bool GeState::write_command(GeCommand command, std::uint32_t argument) {
    // The lighting and material block is decoded by its own state object, which
    // also owns the four light parameter ranges that are not named commands here.
    if (lighting.write_register(static_cast<std::uint8_t>(command), argument)) {
        if (command == GeCommand::LightingEnable) lighting_enabled = argument != 0;
        if (command == GeCommand::ReverseNormal) reverse_normal = argument != 0;
        return true;
    }

    switch (command) {
    case GeCommand::FrameBufPtr:
        frame_address = argument;
        return true;
    case GeCommand::FrameBufWidth:
        // Low 10 bits are the stride in pixels, bits 16-23 the address high bits.
        frame_stride = static_cast<std::uint16_t>(argument & 0x3FFu);
        return true;
    case GeCommand::FrameBufPixFormat:
        frame_format = static_cast<GePixelFormat>(argument & 0x3u);
        return true;
    case GeCommand::ZBufPtr:
        depth_address = argument;
        return true;
    case GeCommand::ZBufWidth:
        depth_stride = static_cast<std::uint16_t>(argument & 0x3FFu);
        return true;
    case GeCommand::Scissor1:
        scissor_left = static_cast<int>(argument & 0x3FFu);
        scissor_top = static_cast<int>((argument >> 10) & 0x3FFu);
        return true;
    case GeCommand::Scissor2:
        scissor_right = static_cast<int>(argument & 0x3FFu);
        scissor_bottom = static_cast<int>((argument >> 10) & 0x3FFu);
        return true;
    case GeCommand::MinZ:
        min_z = static_cast<std::uint16_t>(argument & 0xFFFFu);
        return true;
    case GeCommand::MaxZ:
        max_z = static_cast<std::uint16_t>(argument & 0xFFFFu);
        return true;
    case GeCommand::OffsetX:
        offset_x = static_cast<std::int8_t>(argument >> 16);
        transform.offset_x = offset_x;
        return true;
    case GeCommand::OffsetY:
        offset_y = static_cast<std::int8_t>(argument >> 16);
        transform.offset_y = offset_y;
        return true;
    case GeCommand::Origin:
        origin = argument;
        return true;
    case GeCommand::Base:
        base = argument;
        return true;
    case GeCommand::VertexType:
        vertex_type = argument;
        return true;
    case GeCommand::WorldMatrixNumber:
        transform.world_number = argument & 7u;
        return true;
    case GeCommand::WorldMatrixData:
        transform.write_matrix(GeMatrixSlot::World, argument);
        return true;
    case GeCommand::ViewMatrixNumber:
        transform.view_number = argument & 7u;
        return true;
    case GeCommand::ViewMatrixData:
        transform.write_matrix(GeMatrixSlot::View, argument);
        return true;
    case GeCommand::ProjMatrixNumber:
        transform.projection_number = argument & 0xFu;
        // Loading a projection matrix replaces whatever was there.
        if (transform.projection_loaded) {
            transform.reset_matrix(GeMatrixSlot::Projection);
        }
        return true;
    case GeCommand::ProjMatrixData:
        transform.write_matrix(GeMatrixSlot::Projection, argument);
        return true;
    case GeCommand::TgenMatrixData:
        transform.write_matrix(GeMatrixSlot::Texture, argument);
        return true;
    case GeCommand::ViewportXScale:
        transform.viewport_scale[0] = ge_float24(argument);
        return true;
    case GeCommand::ViewportYScale:
        transform.viewport_scale[1] = ge_float24(argument);
        return true;
    case GeCommand::ViewportZScale:
        transform.viewport_scale[2] = ge_float24(argument);
        return true;
    case GeCommand::ViewportXCenter:
        transform.viewport_center[0] = ge_float24(argument);
        return true;
    case GeCommand::ViewportYCenter:
        transform.viewport_center[1] = ge_float24(argument);
        return true;
    case GeCommand::ViewportZCenter:
        transform.viewport_center[2] = ge_float24(argument);
        return true;
    case GeCommand::ShadeMode:
        shade_mode = argument & 1u;
        return true;
    case GeCommand::Cull:
        cull_mode = argument & 3u;
        return true;
    case GeCommand::CullFaceEnable:
        cull_face_enabled = argument != 0;
        return true;
    case GeCommand::LightingEnable:
        lighting_enabled = argument != 0;
        return true;
    case GeCommand::ReverseNormal:
        reverse_normal = argument != 0;
        return true;
    case GeCommand::TextureMapEnable:
        texture_enabled = argument != 0;
        return true;
    case GeCommand::TexFormat:
        texture_format = static_cast<GeTextureFormat>(argument & 0xFu);
        return true;
    case GeCommand::TexAddr0:
        texture_address = argument & 0xFFFFFFu;
        return true;
    case GeCommand::TexBufWidth0:
        texture_stride = static_cast<std::uint16_t>(argument & 0x3FFu);
        return true;
    case GeCommand::TexSize0:
        texture_width = static_cast<int>((argument & 0xFFu) + 1u);
        texture_height = static_cast<int>(((argument >> 8) & 0xFFu) + 1u);
        return true;
    case GeCommand::ClutAddr:
        clut_address = (clut_address & 0xFF000000u) | (argument & 0xFFFFFFu);
        return true;
    case GeCommand::ClutAddrUpper:
        clut_address = (clut_address & 0x00FFFFFFu) | ((argument & 0xFFu) << 24);
        return true;
    case GeCommand::ClutFormat:
        clut_format = argument;
        return true;
    case GeCommand::TexMode:
        texture_swizzle = ((argument >> 1) & 1u) != 0;
        return true;
    case GeCommand::TexFunc:
        texture_func_mode = argument & 0x3u;
        return true;
    case GeCommand::TexEnvColor:
        texture_env_color = argument & 0xFFFFFFu;
        return true;
    case GeCommand::TexWrap:
        texture_wrap = argument;
        return true;
    case GeCommand::TexFilter:
        texture_filter = argument;
        return true;
    case GeCommand::TexScaleU:
        texture_scale_u = ge_float24(argument);
        return true;
    case GeCommand::TexScaleV:
        texture_scale_v = ge_float24(argument);
        return true;
    case GeCommand::TexOffsetU:
        texture_offset_u = ge_float24(argument);
        return true;
    case GeCommand::TexOffsetV:
        texture_offset_v = ge_float24(argument);
        return true;
    case GeCommand::AlphaBlendEnable:
        alpha_blend_enabled = argument != 0;
        return true;
    case GeCommand::BlendMode:
        blend_mode = argument;
        return true;
    case GeCommand::BlendFixedA:
        blend_fixed_a = argument & 0xFFFFFFu;
        return true;
    case GeCommand::BlendFixedB:
        blend_fixed_b = argument & 0xFFFFFFu;
        return true;
    case GeCommand::AlphaTestEnable:
        alpha_test_enabled = argument != 0;
        return true;
    case GeCommand::AlphaTest:
        alpha_test = argument;
        return true;
    case GeCommand::ZTestEnable:
        z_test_enabled = argument != 0;
        return true;
    case GeCommand::ZTest:
        z_test = argument;
        return true;
    case GeCommand::ZWriteDisable:
        z_write_disabled = argument != 0;
        return true;
    case GeCommand::ColorTestEnable:
        color_test_enabled = argument != 0;
        return true;
    case GeCommand::ColorTest:
        color_test = argument;
        return true;
    case GeCommand::ColorRef:
        color_ref = argument & 0xFFFFFFu;
        return true;
    case GeCommand::ColorTestMask:
        color_test_mask = argument & 0xFFFFFFu;
        return true;
    case GeCommand::ClearMode:
        clear_mode = argument != 0;
        return true;
        case GeCommand::BoneMatrixNumber:
            transform.bone_count = argument & 0x7u;
            transform.bone_cursor = 0;
            return true;
        case GeCommand::BoneMatrixData:
            transform.write_bone(ge_float24(argument));
            return true;
        case GeCommand::MorphWeight0:
        case GeCommand::MorphWeight1:
        case GeCommand::MorphWeight2:
        case GeCommand::MorphWeight3:
        case GeCommand::MorphWeight4:
        case GeCommand::MorphWeight5:
        case GeCommand::MorphWeight6:
        case GeCommand::MorphWeight7:
            morph_weights[static_cast<std::uint8_t>(command) - 0x2Cu] = ge_float24(argument);
            return true;
        case GeCommand::PatchDivision:
            patch_division = argument & 0xFFFFu;
            return true;
        case GeCommand::PatchPrimitive:
            patch_primitive = argument & 0x3u;
            return true;
        case GeCommand::PatchFacing:
            patch_facing = argument & 0x1u;
            return true;
        case GeCommand::TransferSrc:
            transfer_src = argument & 0xFFFFFFu;
            return true;
        case GeCommand::TransferSrcWidth:
            transfer_src_width = argument & 0x3u;
            return true;
        case GeCommand::TransferDst:
            transfer_dst = argument & 0xFFFFFFu;
            return true;
        case GeCommand::TransferDstWidth:
            transfer_dst_width = argument & 0x3u;
            return true;
        case GeCommand::TransferSrcPos:
            transfer_src_pos = argument & 0x7FF7FFu;
            return true;
        case GeCommand::TransferDstPos:
            transfer_dst_pos = argument & 0x7FF7FFu;
            return true;
        case GeCommand::TransferSize:
            transfer_size = argument & 0x7FF7FFu;
            return true;
        case GeCommand::DitherEnable:
            dither_enabled = argument != 0;
            return true;
        case GeCommand::FogEnable:
            fog_enabled = argument != 0;
            return true;
        case GeCommand::Fog1:
            fog_near = static_cast<std::uint16_t>(argument & 0xFFFFu);
            fog_far = static_cast<std::uint16_t>((argument >> 16) & 0xFFFFu);
            return true;
        case GeCommand::Fog2: {
            const auto signed_half = [](std::uint32_t bits) {
                return static_cast<float>(static_cast<std::int16_t>(bits & 0xFFFFu)) / 16.0f;
            };
            fog_slope = signed_half(argument);
            fog_offset = signed_half(argument >> 16);
            return true;
        }
        case GeCommand::FogColor:
            fog_color = ge_decode_color(argument, GePixelFormat::Rgba8888);
            return true;
    default:
        return false;
    }
}

    std::uint32_t GeState::apply_fog(std::uint32_t color, std::uint16_t depth) const noexcept {
        const int near = static_cast<int>(fog_near);
        const int far = static_cast<int>(fog_far);
        float factor = 0.0f;
        if (far > near) {
            factor = (static_cast<float>(static_cast<int>(depth) - near)) /
                     static_cast<float>(far - near);
        } else {
            // Degenerate or inverted range: everything at or past the near plane is fogged.
            factor = depth >= fog_near ? 1.0f : 0.0f;
        }
        factor = factor < 0.0f ? 0.0f : (factor > 1.0f ? 1.0f : factor);
        if (factor == 0.0f) return color;

        const auto mix = [factor](std::uint32_t value, std::uint32_t target) {
            return static_cast<std::uint32_t>(static_cast<float>(value) +
                                              (static_cast<float>(target) - static_cast<float>(value)) * factor + 0.5f);
        };
        const auto channel = [](std::uint32_t argb, int shift) {
            return static_cast<std::uint32_t>((argb >> shift) & 0xFFu);
        };
        const std::uint32_t r = mix(channel(color, 16), channel(fog_color, 16));
        const std::uint32_t g = mix(channel(color, 8), channel(fog_color, 8));
        const std::uint32_t b = mix(channel(color, 0), channel(fog_color, 0));
        const std::uint32_t a = mix(channel(color, 24), channel(fog_color, 24));
        return (a << 24) | (r << 16) | (g << 8) | b;
    }

    GeBlendFactor GeState::blend_source_factor() const noexcept {
    return static_cast<GeBlendFactor>(blend_mode & 0xFu);
}

GeBlendFactor GeState::blend_destination_factor() const noexcept {
    return static_cast<GeBlendFactor>((blend_mode >> 4) & 0xFu);
}

GeBlendOp GeState::blend_operation() const noexcept {
    return static_cast<GeBlendOp>((blend_mode >> 8) & 0x7u);
}

GeTextureFunction GeState::texture_function() const noexcept {
    return static_cast<GeTextureFunction>(texture_func_mode & 0x3u);
}

GeCompareFunction GeState::alpha_test_function() const noexcept {
    return static_cast<GeCompareFunction>((alpha_test >> 8) & 0x7u);
}

GeCompareFunction GeState::z_test_function() const noexcept {
    return static_cast<GeCompareFunction>((z_test >> 8) & 0x7u);
}

} // namespace vr::psp
