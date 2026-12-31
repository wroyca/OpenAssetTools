#include "ZoneDefWriterIW5.h"

#include "Game/IW5/IW5.h"
#include "Game/IW5/Localize/LocalizeFilesIW5.h"

#include <cstdint>
#include <format>
#include <string>
#include <unordered_set>
#include <vector>

using namespace IW5;

void ZoneDefWriter::WriteMetaData(ZoneDefinitionOutputStream& stream, const Zone& zone) const
{
    const auto hex = [](const std::vector<std::uint8_t>& bytes)
    {
        std::string value;
        value.reserve(bytes.size() * 2u);
        for (const auto byte : bytes)
            value += std::format("{:02x}", byte);

        return value;
    };

    if (!zone.m_timestamp.empty())
        stream.WriteMetaData("timestamp", hex(zone.m_timestamp));
    if (!zone.m_signature.empty())
        stream.WriteMetaData("signature", hex(zone.m_signature));
}

void ZoneDefWriter::WriteContent(ZoneDefinitionOutputStream& stream, const Zone& zone, const ZoneDefFilter& filter) const
{
    const auto* game = IGame::GetGameById(zone.m_game_id);

    std::vector<const XAssetInfoGeneric*> assets;
    if (!zone.m_asset_list.empty())
        assets.assign(zone.m_asset_list.begin(), zone.m_asset_list.end());
    else
    {
        for (const auto* asset : zone.m_pools)
        {
            if (asset->m_type == ASSET_TYPE_MENULIST)
                assets.emplace_back(asset);
        }

        for (const auto* asset : zone.m_pools)
        {
            if (asset->m_type != ASSET_TYPE_MENULIST)
                assets.emplace_back(asset);
        }
    }

    if (!zone.UnlistedReferences().empty())
        stream.WriteEntry("ignore", zone.UnlistedReferencesName());

    if (filter.ShouldWriteAssetType(ASSET_TYPE_SCRIPTFILE))
    {
        for (const auto* script : zone.m_pools.PoolAssets<AssetScript>())
        {
            if (script->IsReference())
                continue;

            stream.WriteEntry("include", std::format("{}_scripts", zone.m_name));
            break;
        }
    }

    for (auto index = 0uz; index < zone.m_script_strings.Count(); index++)
    {
        if (const auto* value = zone.m_script_strings.CValue(index))
            stream.WriteEntry("scriptstring", value);
    }

    const auto localizeFileNames = GetLocalizeFileNames(zone);
    std::unordered_set<std::string> localizeFilesWritten;
    std::unordered_set<const XAssetInfoGeneric*> written;
    for (const auto* asset : assets)
    {
        if (!written.emplace(asset).second)
            continue;

        if (asset->m_type == ASSET_TYPE_LOCALIZE_ENTRY)
        {
            if (filter.ShouldWriteAssetType(ASSET_TYPE_LOCALIZE_ENTRY))
            {
                if (const auto& fileName = localizeFileNames.at(asset); localizeFilesWritten.emplace(fileName).second)
                    stream.WriteEntry(*game->GetAssetTypeName(ASSET_TYPE_LOCALIZE_ENTRY), fileName);
            }

            continue;
        }

        if (filter.ShouldWriteAsset(*asset))
            stream.WriteEntry(*game->GetAssetTypeName(asset->m_type), filter.EntryName(*asset));
    }
}
