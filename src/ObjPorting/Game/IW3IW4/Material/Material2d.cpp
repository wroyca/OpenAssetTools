#include "Material2d.h"

#include "TechsetDigest.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <format>
#include <span>
#include <string_view>

namespace porting::iw3_iw4
{
    namespace
    {
        constexpr std::string_view IW3_2D_DIGEST = "f4bdb732d5b3139ee3cb270727c3316213e5850a6edca525d590fe4d61b0705e";
        constexpr std::string_view IW4_2D_DIGEST = "aaff3135cabeea9aa62cb7f97d77eff3d89cbda41a0fa6facba5370257fae59b";

        constexpr std::uint32_t BLEND_OP_DISABLED = 0;
        constexpr std::uint32_t BLEND_OP_ADD = 1;
        constexpr std::uint32_t BLEND_ZERO = 1;
        constexpr std::uint32_t BLEND_ONE = 2;
        constexpr std::uint32_t BLEND_SRC_COLOR = 3;
        constexpr std::uint32_t BLEND_SRC_ALPHA = 5;
        constexpr std::uint32_t BLEND_INV_SRC_ALPHA = 6;
        constexpr std::uint32_t BLEND_DEST_ALPHA = 7;
        constexpr std::uint32_t BLEND_INV_DEST_ALPHA = 8;
        constexpr std::uint32_t BLEND_INV_DEST_COLOR = 10;

        constexpr std::uint32_t ALPHA_TEST_FIELD = 0x3800u;
        constexpr std::uint32_t ALPHA_TEST_DISABLED = 0x800u;
        constexpr std::uint32_t ALPHA_TEST_GT_0 = 0x1000u;
        constexpr std::uint32_t CULL_FIELD = 0xc000u;
        constexpr std::uint32_t CULL_BACK = 0x8000u;
        constexpr std::uint32_t ALPHA_BLEND_FIELD = 0x07ff0000u;
        constexpr std::uint32_t COLOR_WRITE_RGB = 0x08000000u;
        constexpr std::uint32_t COLOR_WRITE_ALPHA = 0x10000000u;
        constexpr std::uint32_t IW4_GAMMA_WRITE = 0x40000000u;
        constexpr std::uint32_t POLYMODE_LINE = 0x80000000u;

        struct BlendFunc
        {
            std::uint32_t m_op;
            std::uint32_t m_src;
            std::uint32_t m_dst;

            bool operator==(const BlendFunc& other) const = default;
        };

        BlendFunc RgbBlend(const std::uint32_t stateBits0)
        {
            return {.m_op = (stateBits0 >> 8) & 7, .m_src = stateBits0 & 0xf, .m_dst = (stateBits0 >> 4) & 0xf};
        }

        std::uint32_t AlphaBlendBits(const BlendFunc& blend)
        {
            return blend.m_src << 16 | blend.m_dst << 20 | blend.m_op << 24;
        }

        constexpr std::array PRESET_RGB_BLENDS{
            BlendFunc{.m_op = BLEND_OP_ADD,      .m_src = BLEND_ONE,            .m_dst = BLEND_ONE          },
            BlendFunc{.m_op = BLEND_OP_ADD,      .m_src = BLEND_SRC_ALPHA,      .m_dst = BLEND_INV_SRC_ALPHA},
            BlendFunc{.m_op = BLEND_OP_ADD,      .m_src = BLEND_ZERO,           .m_dst = BLEND_SRC_COLOR    },
            BlendFunc{.m_op = BLEND_OP_DISABLED, .m_src = BLEND_ONE,            .m_dst = BLEND_ZERO         },
            BlendFunc{.m_op = BLEND_OP_ADD,      .m_src = BLEND_INV_DEST_COLOR, .m_dst = BLEND_ONE          },
        };

        struct SortKeyPair
        {
            unsigned char m_iw3;
            unsigned char m_iw4;
        };

        constexpr std::array SORT_KEYS_2D{
            SortKeyPair{.m_iw3 = 43, .m_iw4 = 47},
            SortKeyPair{.m_iw3 = 4,  .m_iw4 = 34},
        };

        struct Techset2dSpec
        {
            const char* m_technique_name;
            unsigned m_world_matrix_source;
            unsigned m_view_projection_matrix_source;
        };

        template<typename Techset_t>
        std::optional<std::string>
            Check2dTechsetCommon(const Techset_t& techset, const size_t techniqueCount, const size_t unlitIndex, const Techset2dSpec& spec)
        {
            if (techset.worldVertFormat != 0)
                return std::format("its world vertex format is {} instead of 0", static_cast<unsigned>(techset.worldVertFormat));

            for (auto i = 0u; i < techniqueCount; i++)
            {
                if (i != unlitIndex && techset.techniques[i])
                    return std::format("it has a technique in slot {} besides the unlit one", i);
            }

            const auto* technique = techset.techniques[unlitIndex];
            if (!technique)
                return "it has no unlit technique";

            if (!technique->name || std::strcmp(technique->name, spec.m_technique_name) != 0)
                return std::format(R"(its unlit technique is not "{}")", spec.m_technique_name);

            if (technique->flags != 0 || technique->passCount != 1)
                return std::format(R"(its technique "{}" does not have one pass and no flags)", spec.m_technique_name);

            const auto& pass = technique->passArray[0];
            if (pass.customSamplerFlags != 0)
                return "its pass uses custom samplers";

            const auto argCount = static_cast<unsigned>(pass.perPrimArgCount) + pass.perObjArgCount + pass.stableArgCount;
            const auto& args = pass.args;
            if (argCount != 3 || !args || args[0].type != 3 || args[0].dest != 4 || args[0].u.codeConst.index != spec.m_world_matrix_source
                || args[0].u.codeConst.firstRow != 0 || args[0].u.codeConst.rowCount != 4 || args[1].type != 3 || args[1].dest != 0
                || args[1].u.codeConst.index != spec.m_view_projection_matrix_source || args[1].u.codeConst.firstRow != 0 || args[1].u.codeConst.rowCount != 4
                || args[2].type != 2 || args[2].dest != 0 || args[2].u.nameHash != COLOR_MAP_HASH)
            {
                return "its pass does not take exactly the world matrix, the view projection matrix and the color map";
            }

            return std::nullopt;
        }
    } // namespace

    bool HasTechsetPrefix(const std::string& materialName)
    {
        return materialName.starts_with("m/") || materialName.starts_with("mc/") || materialName.starts_with("w/") || materialName.starts_with("wc/");
    }

    std::optional<std::string> Check2dTechset(const IW3::MaterialTechniqueSet& techset)
    {
        static constexpr Techset2dSpec SPEC{
            .m_technique_name = "vertcol_simple2d",
            .m_world_matrix_source = IW3::CONST_SRC_CODE_TRANSPOSE_WORLD_MATRIX,
            .m_view_projection_matrix_source = IW3::CONST_SRC_CODE_TRANSPOSE_VIEW_PROJECTION_MATRIX,
        };

        if (auto error = Check2dTechsetCommon(techset, IW3::TECHNIQUE_COUNT, IW3::TECHNIQUE_UNLIT, SPEC))
            return error;

        const auto digest = TechsetDigest(techset);
        if (!digest)
            return digest.error();
        if (*digest != IW3_2D_DIGEST)
            return std::format("it is not the stock implementation (digest {})", *digest);

        return std::nullopt;
    }

    std::optional<std::string> Check2dTechset(const IW4::MaterialTechniqueSet& techset, const AssetLookup& lookup)
    {
        static constexpr Techset2dSpec SPEC{
            .m_technique_name = "trivial_vertcol_simple2d",
            .m_world_matrix_source = IW4::CONST_SRC_CODE_TRANSPOSE_WORLD_MATRIX0,
            .m_view_projection_matrix_source = IW4::CONST_SRC_CODE_TRANSPOSE_VIEW_PROJECTION_MATRIX,
        };

        if (auto error = Check2dTechsetCommon(techset, IW4::TECHNIQUE_COUNT, IW4::TECHNIQUE_UNLIT, SPEC))
            return error;

        const auto digest = TechsetDigest(techset, lookup);
        if (!digest)
            return digest.error();
        if (*digest != IW4_2D_DIGEST)
            return std::format("it is not the stock implementation (digest {})", *digest);

        return std::nullopt;
    }

    std::optional<unsigned char> Iw4SortKeyFor2d(const unsigned char iw3SortKey)
    {
        const auto pair = std::ranges::find(SORT_KEYS_2D, iw3SortKey, &SortKeyPair::m_iw3);
        if (pair == SORT_KEYS_2D.end())
            return std::nullopt;

        return pair->m_iw4;
    }

    std::optional<unsigned char> Iw3SortKeyFor2d(const unsigned char iw4SortKey)
    {
        const auto pair = std::ranges::find(SORT_KEYS_2D, iw4SortKey, &SortKeyPair::m_iw4);
        if (pair == SORT_KEYS_2D.end())
            return std::nullopt;

        return pair->m_iw3;
    }

    std::optional<std::string> Check2dGameFlags(const unsigned char gameFlags)
    {
        if (gameFlags != 0 && gameFlags != 4 && gameFlags != 8)
            return std::format("its game flags {:#x} are not one of 0, 0x4 and 0x8", gameFlags);

        return std::nullopt;
    }

    std::optional<std::string> Check2dRgbBlend(const std::uint32_t stateBits0)
    {
        const auto blend = RgbBlend(stateBits0);
        if (blend.m_op != BLEND_OP_DISABLED
            && (blend.m_src == BLEND_DEST_ALPHA || blend.m_src == BLEND_INV_DEST_ALPHA || blend.m_dst == BLEND_DEST_ALPHA
                || blend.m_dst == BLEND_INV_DEST_ALPHA))
        {
            return "its blend function reads the destination alpha, which each game writes in its own way";
        }

        return std::nullopt;
    }

    bool IsPresetRgbBlend(const std::uint32_t stateBits0)
    {
        return std::ranges::find(PRESET_RGB_BLENDS, RgbBlend(stateBits0)) != PRESET_RGB_BLENDS.end();
    }

    std::uint32_t Iw3Default2dStateBits0(const std::uint32_t stateBits0)
    {
        auto result = stateBits0 & ~(IW4_GAMMA_WRITE | POLYMODE_LINE | ALPHA_BLEND_FIELD);
        const auto blend = RgbBlend(stateBits0);

        if ((stateBits0 & ALPHA_TEST_FIELD) == ALPHA_TEST_DISABLED && blend.m_op == BLEND_OP_ADD && blend.m_src == BLEND_SRC_ALPHA
            && (blend.m_dst == BLEND_INV_SRC_ALPHA || blend.m_dst == BLEND_ONE))
        {
            result = (result & ~ALPHA_TEST_FIELD) | ALPHA_TEST_GT_0;
        }

        if (blend.m_op == BLEND_OP_DISABLED)
            result |= AlphaBlendBits({.m_op = BLEND_OP_DISABLED, .m_src = BLEND_ONE, .m_dst = BLEND_ZERO});
        else
            result |= AlphaBlendBits({.m_op = BLEND_OP_ADD, .m_src = BLEND_INV_DEST_ALPHA, .m_dst = BLEND_ONE});

        return result | COLOR_WRITE_RGB | COLOR_WRITE_ALPHA;
    }

    std::uint32_t Iw4StateBits0For2d(const std::uint32_t iw3StateBits0)
    {
        return (iw3StateBits0 & ~(IW4_GAMMA_WRITE | ALPHA_BLEND_FIELD)) | AlphaBlendBits({.m_op = BLEND_OP_DISABLED, .m_src = BLEND_ONE, .m_dst = BLEND_ZERO});
    }

    unsigned char Iw4StateFlagsFor2d(const std::uint32_t stateBits0)
    {
        return static_cast<unsigned char>(IW4::STATE_FLAG_AMBIENT | ((stateBits0 & CULL_FIELD) == CULL_BACK ? IW4::STATE_FLAG_CULL_BACK : 0));
    }
} // namespace porting::iw3_iw4
