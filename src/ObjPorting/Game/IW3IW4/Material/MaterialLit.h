#pragma once

#include "Game/IW3/IW3.h"
#include "Game/IW4/IW4.h"
#include "Porting/AssetLookup.h"

#include <array>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace porting::iw3_iw4
{
    enum class LitAlphaTest : std::uint8_t
    {
        NONE,
        GE128
    };

    enum class LitBlend : std::uint8_t
    {
        REPLACE,
        BLEND,
        MULTIPLY,
        MULTIPLY_2X,
        ADD,
        SCREEN,
        ONE_INV_SRC_ALPHA,
        SRC_ALPHA_ONE
    };

    enum class LitSort : std::uint8_t
    {
        OPAQUE,
        OPAQUE_AMBIENT,
        BLEND_ADDITIVE,
        WINDOW_INSIDE,
        WINDOW_OUTSIDE,
        VIEWMODEL_EFFECT,
        VIEWMODEL_LIT,
        SKY,
        TRANSPARENT_WATER,
        MULTIPLICATIVE,
        EFFECT_BLEND_ADDITIVE,
        EFFECT_AUTO,
        AFTER_EFFECTS_MIDDLE,
        AFTER_EFFECTS_TOP,
        NO_CAMERA_WORLD,
        NO_CAMERA_MODEL,
        DECAL_BOTTOM_1,
        DECAL_BOTTOM_2,
        DECAL_BOTTOM_3,
        STATIC_DECAL,
        DECAL_MIDDLE_1,
        DECAL_MIDDLE_2,
        DECAL_MIDDLE_3,
        WEAPON_IMPACT,
        DECAL_TOP_1,
        DECAL_TOP_2,
        DECAL_TOP_3,
        DISTORTION
    };

    enum class LitPolygonOffset : std::uint8_t
    {
        NONE,
        STATIC_DECAL,
        WEAPON_IMPACT
    };

    enum class LitShading : std::uint8_t
    {
        LIT,
        AMBIENT,
        UNLIT,
        REFLEX_SIGHT,
        SKY,
        WATER,
        EFFECT,
        DISTORTION,
        SHADOW_CASTER
    };

    enum class LitCull : std::uint8_t
    {
        BACK,
        NONE
    };

    enum class LitGeometry : std::uint8_t
    {
        MODEL,
        WORLD,
        CODE
    };

    enum class LitDepthTest : std::uint8_t
    {
        LESS_EQUAL,
        LESS,
        EQUAL,
        ALWAYS,
        DISABLED
    };

    struct LitStateRules;

    struct LitFamily
    {
        const char* m_iw3_techset;
        const char* m_iw4_techset;
        LitShading m_shading;
        LitGeometry m_geometry;
        bool m_normal;
        bool m_specular;
        bool m_detail;
        bool m_tint;
        unsigned char m_iw3_detail_semantic;
        unsigned char m_iw4_detail_semantic;
        LitAlphaTest m_alpha_test;
        LitBlend m_blend;
        bool m_shadow;
        unsigned char m_iw3_game_flags;
        unsigned char m_iw4_game_flags;
        unsigned m_coverage_channel;
        std::span<const LitSort> m_sorts;
        const LitStateRules* m_iw3_rules;
        const LitStateRules* m_iw4_rules;
        std::span<const char* const> m_iw3_digests;
        std::span<const char* const> m_iw4_digests;
        bool m_sun_fog;
        bool m_falloff = false;
        bool m_feather = false;
        bool m_atlas = false;
        std::span<const char* const> m_iw3_unpremultiplied_digests = {};
        std::span<const char* const> m_iw4_unpremultiplied_digests = {};
        bool m_from_iw4_only = false;
        bool m_skin = false;
        bool m_flag = false;
        bool m_eye_offset = false;
        bool m_unread_normal = false;
        bool m_zero_eye_offset = false;
        bool m_unread_feather = false;
        bool m_add_without_alpha = false;
    };

    [[nodiscard]] std::vector<const LitFamily*> FindIw3LitFamilies(const char* techsetName);
    [[nodiscard]] const LitFamily* FindIw3LitFamily(const char* techsetName);
    [[nodiscard]] const LitFamily* FindIw4LitFamily(const char* techsetName);
    [[nodiscard]] std::vector<const LitFamily*> FindIw4LitFamilies(const char* techsetName);

    struct LitTexture
    {
        unsigned m_name_hash;
        char m_name_start;
        char m_name_end;
        unsigned char m_sampler_state;
    };

    struct SpecularParameters
    {
        float m_min;
        float m_max;
        float m_exponent;
    };

    struct FalloffParameters
    {
        std::array<float, 4> m_begin_color;
        std::array<float, 4> m_end_color;
        std::array<float, 4> m_parms;
    };

    struct LitProperties
    {
        const LitFamily* m_family;
        LitCull m_cull;
        LitAlphaTest m_alpha_test;
        LitSort m_sort;
        bool m_depth_write;
        LitPolygonOffset m_polygon_offset;
        LitDepthTest m_depth_test;
        bool m_no_marks;
        unsigned m_surface_type;
        std::optional<std::array<float, 4>> m_color_tint;
        std::optional<SpecularParameters> m_specular;
        std::optional<std::array<float, 2>> m_detail_scale;
        std::optional<FalloffParameters> m_falloff;
        std::optional<std::array<float, 3>> m_water_color;
        std::optional<std::array<float, 4>> m_feather;
        std::optional<std::array<float, 4>> m_distortion_scale;
        std::optional<std::array<float, 4>> m_eye_offset;
        unsigned char m_atlas_rows = 1;
        unsigned char m_atlas_columns = 1;
        std::vector<LitTexture> m_textures;
    };

    struct LitWorldRequirements
    {
        bool m_primary_lightmap;
        bool m_secondary_lightmap;
        bool m_reflection_probe;
        bool m_baked_primary_light;
        std::optional<unsigned char> m_fog_types;
        unsigned m_accepted_fog_types;
    };

    struct StateTable
    {
        std::vector<unsigned char> m_entries;
        std::vector<std::pair<std::uint32_t, std::uint32_t>> m_bits;
    };

    inline constexpr unsigned char NO_MARKS_GAME_FLAG = 0x04;
    inline constexpr unsigned char BAKED_PRIMARY_LIGHT_GAME_FLAG = 0x02;
    inline constexpr unsigned char SKY_GAME_FLAG = 0x08;
    inline constexpr unsigned char IW4_NO_MARKS_GAME_FLAGS = 0x05;
    inline constexpr unsigned char LIT_OPAQUE_SORT_KEY_IW3 = 4;
    inline constexpr unsigned char LIT_OPAQUE_SORT_KEY_IW4 = 1;
    inline constexpr unsigned IW3_SURFACE_TYPE_COUNT = 29;
    inline constexpr unsigned ENV_MAP_PARMS_HASH = 0x3d9994dcu;
    inline constexpr unsigned NORMAL_MAP_HASH = 0x59d30d0fu;
    inline constexpr unsigned WATER_COLOR_HASH = 0xb82a51e8u;
    inline constexpr unsigned COLOR_TINT_HASH = 0xb60c3b3au;
    inline constexpr unsigned DETAIL_SCALE_HASH = 0x08d36a09u;
    inline constexpr unsigned DETAIL_MAP_HASH = 0xeb529b4du;
    inline constexpr unsigned FALLOFF_BEGIN_COLOR_HASH = 0x3d05a1f2u;
    inline constexpr unsigned FALLOFF_END_COLOR_HASH = 0x6b1da6fau;
    inline constexpr unsigned FALLOFF_PARMS_HASH = 0xbdde5cf5u;
    inline constexpr unsigned FEATHER_PARMS_HASH = 0x4d7ea234u;
    inline constexpr unsigned DISTORTION_SCALE_HASH = 0xf37b6913u;
    inline constexpr unsigned FLAG_PARMS_HASH = 0x88aaef51u;
    inline constexpr unsigned EYE_OFFSET_PARMS_HASH = 0x0812c0a9u;
    inline constexpr std::array<float, 4> ZERO_EYE_OFFSET{0.0f, 0.0f, 0.0f, 0.0f};
    inline constexpr std::array<float, 4> IW3_FLAG_PARMS{1.0f, 0.0f, 0.0f, 0.0f};
    inline constexpr unsigned char IW3_DETAIL_MAP_SEMANTIC = 2;
    inline constexpr unsigned char IW4_DETAIL_MAP_SEMANTIC = 3;

    [[nodiscard]] std::expected<LitProperties, std::string>
        RecoverLit(const IW3::Material& material, const IW3::MaterialTechniqueSet& techset, const LitFamily& family);
    [[nodiscard]] std::expected<LitProperties, std::string>
        RecoverLit(const IW4::Material& material, const IW4::MaterialTechniqueSet& techset, const LitFamily& family);
    [[nodiscard]] std::expected<LitProperties, std::string>
        RecoverLit(const IW3::Material& material, const IW3::MaterialTechniqueSet& techset, std::span<const LitFamily* const> candidates);
    [[nodiscard]] std::expected<LitProperties, std::string>
        RecoverLit(const IW4::Material& material, const IW4::MaterialTechniqueSet& techset, std::span<const LitFamily* const> candidates);

    [[nodiscard]] std::optional<std::string> CheckLitTechset(const IW3::MaterialTechniqueSet& techset, const LitFamily& family);
    [[nodiscard]] std::optional<std::string> CheckLitTechset(const IW4::MaterialTechniqueSet& techset, const LitFamily& family, const AssetLookup& lookup);

    inline constexpr unsigned ALL_WORLD_FOG_TYPES = (1u << 1u) | (1u << 2u) | (1u << 3u);
    inline constexpr const char* WORLD_FOG_TYPES_PROPERTY = "world fog types";

    [[nodiscard]] std::expected<unsigned char, std::string> Iw4FogTypes(const IW4::MaterialTechniqueSet& techset, const AssetLookup& lookup);
    [[nodiscard]] unsigned AcceptedWorldFogTypes(const LitFamily& family, unsigned char fogTypes);
    [[nodiscard]] std::string DescribeWorldFogTypes(unsigned accepted);
    [[nodiscard]] LitWorldRequirements Iw3WorldRequirements(const IW3::MaterialTechniqueSet& techset, const LitProperties& properties);
    [[nodiscard]] std::expected<LitWorldRequirements, std::string>
        Iw4WorldRequirements(const IW4::MaterialTechniqueSet& techset, const LitProperties& properties, const AssetLookup& lookup);
    [[nodiscard]] const char* LitNamePrefix(const LitFamily& family);

    [[nodiscard]] StateTable Iw3LitStates(const LitFamily& family,
                                          LitCull cull,
                                          LitAlphaTest alphaTest = LitAlphaTest::NONE,
                                          bool depthWrite = false,
                                          LitPolygonOffset polygonOffset = LitPolygonOffset::NONE,
                                          LitDepthTest depthTest = LitDepthTest::LESS_EQUAL);
    [[nodiscard]] StateTable Iw4LitStates(const LitFamily& family,
                                          LitCull cull,
                                          LitAlphaTest alphaTest = LitAlphaTest::NONE,
                                          bool depthWrite = false,
                                          LitPolygonOffset polygonOffset = LitPolygonOffset::NONE,
                                          LitDepthTest depthTest = LitDepthTest::LESS_EQUAL);
    [[nodiscard]] StateTable Iw3LitStates(const LitProperties& properties);
    [[nodiscard]] StateTable Iw4LitStates(const LitProperties& properties);
    [[nodiscard]] unsigned char Iw3SortKey(const LitProperties& properties);
    [[nodiscard]] unsigned char Iw4SortKey(const LitProperties& properties);
    [[nodiscard]] unsigned char Iw3GameFlags(const LitProperties& properties);
    [[nodiscard]] unsigned char Iw4GameFlags(const LitProperties& properties);

    [[nodiscard]] unsigned char Iw3StateFlags(const IW3::MaterialTechniqueSet& techset, const StateTable& states);
    [[nodiscard]] unsigned char Iw4StateFlags(const IW4::MaterialTechniqueSet& techset, const StateTable& states);
    [[nodiscard]] unsigned char Iw3CameraRegion(const IW3::MaterialTechniqueSet& techset, unsigned char sortKey);
    [[nodiscard]] unsigned char Iw4CameraRegion(const IW4::MaterialTechniqueSet& techset, unsigned char sortKey);

    [[nodiscard]] std::array<float, 4> Iw3EnvMapParms(const LitFamily& family, const SpecularParameters& specular);
    [[nodiscard]] std::array<float, 4> Iw4EnvMapParms(const LitFamily& family, const SpecularParameters& specular);
    [[nodiscard]] std::array<float, 4> Iw3WaterEnvMapParms(const SpecularParameters& specular);
    [[nodiscard]] std::array<float, 4> Iw4WaterEnvMapParms(const SpecularParameters& specular);
    [[nodiscard]] std::array<float, 4> Iw3WaterColor(const std::array<float, 3>& color);
    [[nodiscard]] std::array<float, 4> Iw4WaterColor(const std::array<float, 3>& color);

    [[nodiscard]] unsigned char LitTextureSemantic(unsigned nameHash, unsigned char detailSemantic);
    [[nodiscard]] std::array<float, 4> DetailScaleConstant(const std::array<float, 2>& scale);
} // namespace porting::iw3_iw4
