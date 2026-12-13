#pragma once

#include <cstdint>

#include "psp_ge_lighting.h"
#include "psp_ge_transform.h"

namespace vr::psp {

// Hardware command ids as they appear in the high 8 bits of a GE display-list
// word. Only the commands implemented by this backend are listed; anything
// else surfaces as GeListStatus::UnsupportedCommand rather than being ignored.
enum class GeCommand : std::uint8_t {
    Nop = 0x00,
    Vaddr = 0x01,
    Iaddr = 0x02,
    Prim = 0x04,
    Bezier = 0x05,
    Spline = 0x06,
    BoundingBox = 0x07,
    Jump = 0x08,
    BJump = 0x09,
    Call = 0x0A,
    Ret = 0x0B,
    End = 0x0C,
    Signal = 0x0E,
    Finish = 0x0F,
    Base = 0x10,
    VertexType = 0x12,
    OffsetAddr = 0x13,
    Origin = 0x14,
    Region1 = 0x15,
    Region2 = 0x16,
    LightingEnable = 0x17,
    LightEnable0 = 0x18,
    LightEnable1 = 0x19,
    LightEnable2 = 0x1A,
    LightEnable3 = 0x1B,
    DepthClipEnable = 0x1C,
    CullFaceEnable = 0x1D,
    TextureMapEnable = 0x1E,
    FogEnable = 0x1F,
    DitherEnable = 0x20,
    AlphaBlendEnable = 0x21,
    AlphaTestEnable = 0x22,
    ZTestEnable = 0x23,
    StencilTestEnable = 0x24,
    AntiAliasEnable = 0x25,
    PatchCullEnable = 0x26,
    ColorTestEnable = 0x27,
    LogicOpEnable = 0x28,
    BoneMatrixNumber = 0x2A,
    BoneMatrixData = 0x2B,
    MorphWeight0 = 0x2C,
    MorphWeight1 = 0x2D,
    MorphWeight2 = 0x2E,
    MorphWeight3 = 0x2F,
    MorphWeight4 = 0x30,
    MorphWeight5 = 0x31,
    MorphWeight6 = 0x32,
    MorphWeight7 = 0x33,
    PatchDivision = 0x36,
    PatchPrimitive = 0x37,
    PatchFacing = 0x38,
    WorldMatrixNumber = 0x3A,
    WorldMatrixData = 0x3B,
    ViewMatrixNumber = 0x3C,
    ViewMatrixData = 0x3D,
    ProjMatrixNumber = 0x3E,
    ProjMatrixData = 0x3F,
    TgenMatrixNumber = 0x40,
    TgenMatrixData = 0x41,
    ViewportXScale = 0x42,
    ViewportYScale = 0x43,
    ViewportZScale = 0x44,
    ViewportXCenter = 0x45,
    ViewportYCenter = 0x46,
    ViewportZCenter = 0x47,
    TexScaleU = 0x48,
    TexScaleV = 0x49,
    TexOffsetU = 0x4A,
    TexOffsetV = 0x4B,
    OffsetX = 0x4C,
    OffsetY = 0x4D,
    ShadeMode = 0x50,
    ReverseNormal = 0x51,
    MaterialUpdate = 0x53,
    MaterialEmissive = 0x54,
    MaterialAmbient = 0x55,
    MaterialDiffuse = 0x56,
    MaterialSpecular = 0x57,
    MaterialAlpha = 0x58,
    MaterialSpecularCoef = 0x5B,
    AmbientColor = 0x5C,
    AmbientAlpha = 0x5D,
    LightMode = 0x5E,
    LightType0 = 0x5F,
    LightType1 = 0x60,
    LightType2 = 0x61,
    LightType3 = 0x62,
    Cull = 0x9B,
    FrameBufPtr = 0x9C,
    FrameBufWidth = 0x9D,
    ZBufPtr = 0x9E,
    ZBufWidth = 0x9F,
    TexAddr0 = 0xA0,
    TexBufWidth0 = 0xA8,
    ClutAddr = 0xB0,
    ClutAddrUpper = 0xB1,
    TransferSrc = 0xB2,
    TransferSrcWidth = 0xB3,
    TransferDst = 0xB4,
    TransferDstWidth = 0xB5,
    TexSize0 = 0xB8,
    TexMapMode = 0xC0,
    TexShadeLs = 0xC1,
    TexMode = 0xC2,
    TexFormat = 0xC3,
    LoadClut = 0xC4,
    ClutFormat = 0xC5,
    TexFilter = 0xC6,
    TexWrap = 0xC7,
    TexLevel = 0xC8,
    TexFunc = 0xC9,
    TexEnvColor = 0xCA,
    TexFlush = 0xCB,
    TexSync = 0xCC,
    Fog1 = 0xCD,
    Fog2 = 0xCE,
    FogColor = 0xCF,
    TexLodSlope = 0xD0,
    FrameBufPixFormat = 0xD2,
    ClearMode = 0xD3,
    Scissor1 = 0xD4,
    Scissor2 = 0xD5,
    MinZ = 0xD6,
    MaxZ = 0xD7,
    ColorTest = 0xD8,
    ColorRef = 0xD9,
    ColorTestMask = 0xDA,
    AlphaTest = 0xDB,
    StencilTest = 0xDC,
    StencilOp = 0xDD,
    ZTest = 0xDE,
    BlendMode = 0xDF,
    BlendFixedA = 0xE0,
    BlendFixedB = 0xE1,
    Dith0 = 0xE2,
    LogicOp = 0xE6,
    ZWriteDisable = 0xE7,
    MaskRgb = 0xE8,
    MaskAlpha = 0xE9,
    TransferStart = 0xEA,
    TransferSrcPos = 0xEB,
    TransferDstPos = 0xEC,
    TransferSize = 0xEE,
    NopFF = 0xFF
};

enum class GePixelFormat : std::uint8_t { Rgb565 = 0, Rgba5551 = 1, Rgba4444 = 2, Rgba8888 = 3 };

enum class GeTextureFormat : std::uint8_t {
    Rgb565 = 0,
    Rgba5551 = 1,
    Rgba4444 = 2,
    Rgba8888 = 3,
    Clut4 = 4,
    Clut8 = 5,
    Dxt1 = 6,
    Dxt3 = 7,
    Dxt5 = 8
};

// Blend factors use the hardware encoding: each of source and destination
// names the multiplier applied to its own colour.
enum class GeBlendFactor : std::uint8_t {
    OneMinusSource = 0,
    Source = 1,
    Destination = 2,
    OneMinusDestination = 3,
    Fixed = 4,
    OneMinusFixed = 5
};

enum class GeBlendOp : std::uint8_t {
    Add = 0,
    SubtractSourceMinusDestination = 1,
    SubtractDestinationMinusSource = 2,
    Minimum = 3,
    Maximum = 4,
    AbsoluteDifference = 5
};

enum class GeTextureFunction : std::uint8_t { Modulate = 0, Decal = 1, Blend = 2, Replace = 3 };

enum class GeCompareFunction : std::uint8_t { Never = 0, Always = 1, Equal = 2, NotEqual = 3, Less = 4, LessOrEqual = 5, Greater = 6, GreaterOrEqual = 7 };

// Decodes the 24-bit float format the GE uses for texture and viewport
// registers (1 sign bit, 7 exponent bits, 16 mantissa bits, bias 63).
[[nodiscard]] float ge_float24(std::uint32_t bits) noexcept;

// Expands packed pixel words to 0xAARRGGBB.
[[nodiscard]] std::uint32_t ge_decode_color(std::uint32_t raw, GePixelFormat format) noexcept;
[[nodiscard]] std::uint32_t ge_encode_color(std::uint32_t argb, GePixelFormat format) noexcept;

struct GeState {
    // Framebuffer and depth buffer, addresses are VRAM offsets.
    GePixelFormat frame_format{GePixelFormat::Rgba8888};
    std::uint32_t frame_address{0};
    std::uint16_t frame_stride{512};
    std::uint32_t depth_address{0};
    std::uint16_t depth_stride{512};

    int scissor_left{0};
    int scissor_top{0};
    int scissor_right{511};
    int scissor_bottom{271};

    std::uint16_t min_z{0};
    std::uint16_t max_z{0xFFFF};

    // Vertex offsets are 12.4 fixed point like vertex positions.
    int offset_x{0};
    int offset_y{0};
    std::uint32_t origin{0};
    std::uint32_t base{0};

    std::uint32_t vertex_type{0};
    std::uint32_t index_address{0};
    std::uint32_t shade_mode{0};
    std::uint32_t cull_mode{0};
    bool cull_face_enabled{false};
    bool lighting_enabled{false};
    bool reverse_normal{false};
    GeLightingState lighting{};

    bool texture_enabled{false};
    GeTextureFormat texture_format{GeTextureFormat::Rgba8888};
    std::uint32_t texture_address{0};
    std::uint16_t texture_stride{0};
    int texture_width{0};
    int texture_height{0};
    std::uint32_t clut_address{0};
    std::uint32_t clut_format{0};
    bool texture_swizzle{false};
    std::uint32_t texture_func_mode{0};
    std::uint32_t texture_env_color{0};
    std::uint32_t texture_wrap{0};
    std::uint32_t texture_filter{0};
    float texture_scale_u{1.0f};
    float texture_scale_v{1.0f};
    float texture_offset_u{0.0f};
    float texture_offset_v{0.0f};

    bool alpha_blend_enabled{false};
    GeTransformState transform{};

    // Morph targets: one weight per VTYPE morph slot, slot 0 defaulting to 1.
    float morph_weights[8]{1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f};

    // Bezier/spline tessellation. PatchDivision holds the u count in bits 0-7
    // and the v count in bits 8-15; zero means a single division.
    std::uint32_t patch_division{0};
    std::uint32_t patch_primitive{0};
    std::uint32_t patch_facing{0};

    // Block transfer registers, in VRAM byte offsets and 0-3 pixel width codes
    // (0 = 32-bit, 1 = 24-bit, 2 = 16-bit, 3 = 8-bit).
    std::uint32_t transfer_src{0};
    std::uint32_t transfer_src_width{0};
    std::uint32_t transfer_dst{0};
    std::uint32_t transfer_dst_width{0};
    std::uint32_t transfer_src_pos{0};
    std::uint32_t transfer_dst_pos{0};
    std::uint32_t transfer_size{0};

    std::uint32_t blend_mode{0};
    std::uint32_t blend_fixed_a{0};
    std::uint32_t blend_fixed_b{0};

    bool alpha_test_enabled{false};
    std::uint32_t alpha_test{0};
    bool z_test_enabled{false};
    std::uint32_t z_test{0};
    bool z_write_disabled{false};
    bool color_test_enabled{false};
    std::uint32_t color_test{0};
    std::uint32_t color_ref{0};
    std::uint32_t color_test_mask{0};
        bool clear_mode{false};
        bool dither_enabled{false};

        // Fog. Fog1 carries the near and far depth endpoints, Fog2 the slope and
        // offset in 1/16 units. The factor is linear in window depth between the
        // Fog1 endpoints, which is the behaviour the Fog1 registers are defined
        // to describe; the Fog2 slope/offset pair is decoded and exposed so a
        // caller can inspect it, but it does not change the factor here.
        bool fog_enabled{false};
        std::uint16_t fog_near{0};
        std::uint16_t fog_far{0xFFFFu};
        float fog_slope{0.0f};
        float fog_offset{0.0f};
        std::uint32_t fog_color{0xFFFFFFFFu};

        // Blends a fragment toward the fog colour for a window depth in 0..65535.
        [[nodiscard]] std::uint32_t apply_fog(std::uint32_t color, std::uint16_t depth) const noexcept;

    // Returns false when the command is not part of this backend's register
    // surface, so callers can report it instead of silently dropping it.
    [[nodiscard]] bool write_command(GeCommand command, std::uint32_t argument);

    [[nodiscard]] GeBlendFactor blend_source_factor() const noexcept;
    [[nodiscard]] GeBlendFactor blend_destination_factor() const noexcept;
    [[nodiscard]] GeBlendOp blend_operation() const noexcept;
    [[nodiscard]] GeTextureFunction texture_function() const noexcept;
    [[nodiscard]] GeCompareFunction alpha_test_function() const noexcept;
    [[nodiscard]] GeCompareFunction z_test_function() const noexcept;
};

} // namespace vr::psp
