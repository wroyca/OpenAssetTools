#pragma once

#include "Pool/XAssetInfo.h"
#include "Porting/AssetPorter.h"
#include "Zone/Zone.h"

#include <expected>
#include <string>
#include <vector>

namespace porting::iw3_iw4
{
    struct ConvertedWorld
    {
        std::string m_bsp_name;
        XAssetInfoGeneric* m_clip_map = nullptr;
        XAssetInfoGeneric* m_map_ents = nullptr;
        XAssetInfoGeneric* m_com_world = nullptr;
        XAssetInfoGeneric* m_game_world = nullptr;
        XAssetInfoGeneric* m_fx_world = nullptr;
        XAssetInfoGeneric* m_gfx_world = nullptr;
        XAssetInfoGeneric* m_level_script = nullptr;
    };

    [[nodiscard]] std::string WorldBspName(const std::string& mapName);

    [[nodiscard]] std::expected<ConvertedWorld, std::string>
        PortWorldAssets(AssetPorter& porter, Zone& destination, const std::string& sourceMapName, const std::string& destinationMapName);

    [[nodiscard]] std::expected<ConvertedWorld, std::string>
        PortWorld(AssetPorter& porter, Zone& destination, const std::string& sourceMapName, const std::string& destinationMapName);

    [[nodiscard]] std::vector<std::string> ValidateWorld(const Zone& zone, const std::string& mapName);
} // namespace porting::iw3_iw4
