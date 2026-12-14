#pragma once

#include "Game/IW3/IW3.h"
#include "Game/IW4/IW4.h"
#include "Porting/AssetLookup.h"

#include <cstdint>
#include <optional>
#include <string>

namespace porting::iw3_iw4
{
    inline constexpr const char* TECHSET_2D = "2d";
    inline constexpr std::uint32_t COLOR_MAP_HASH = 0xa0ab1041u;
    inline constexpr std::uint32_t STATE_BITS_1_2D = 0xe00e0002u;

    [[nodiscard]] bool HasTechsetPrefix(const std::string& materialName);

    [[nodiscard]] std::optional<std::string> Check2dTechset(const IW3::MaterialTechniqueSet& techset);
    [[nodiscard]] std::optional<std::string> Check2dTechset(const IW4::MaterialTechniqueSet& techset, const AssetLookup& lookup);

    [[nodiscard]] std::optional<unsigned char> Iw4SortKeyFor2d(unsigned char iw3SortKey);
    [[nodiscard]] std::optional<unsigned char> Iw3SortKeyFor2d(unsigned char iw4SortKey);

    [[nodiscard]] std::optional<std::string> Check2dGameFlags(unsigned char gameFlags);
    [[nodiscard]] std::optional<std::string> Check2dRgbBlend(std::uint32_t stateBits0);
    [[nodiscard]] bool IsPresetRgbBlend(std::uint32_t stateBits0);

    [[nodiscard]] std::uint32_t Iw3Default2dStateBits0(std::uint32_t stateBits0);
    [[nodiscard]] std::uint32_t Iw4StateBits0For2d(std::uint32_t iw3StateBits0);
    [[nodiscard]] unsigned char Iw4StateFlagsFor2d(std::uint32_t stateBits0);

    template<typename TextureDef_t> [[nodiscard]] std::optional<std::string> Check2dTextures(const TextureDef_t* textures, const unsigned textureCount)
    {
        if (textureCount == 0)
            return "it has no color map";

        if (textureCount != 1)
            return "it has more than its color map";

        const auto& texture = textures[0];
        if (texture.nameHash != COLOR_MAP_HASH || texture.nameStart != 'c' || texture.nameEnd != 'p')
            return "its only texture is not a color map";

        if (texture.semantic != 0 && texture.semantic != 2)
            return std::string("its color map has a semantic other than 2D and color map");

        if (!texture.u.image)
            return "its color map has no image";

        return std::nullopt;
    }
} // namespace porting::iw3_iw4
