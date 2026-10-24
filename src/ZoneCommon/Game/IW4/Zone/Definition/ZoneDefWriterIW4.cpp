#include "ZoneDefWriterIW4.h"

#include "Game/IW4/IW4.h"

#include "Utils/StringUtils.h"

#include <cstdint>
#include <format>
#include <string>
#include <unordered_set>
#include <vector>

using namespace IW4;

namespace
{
    std::string LocalizeFileOfKey(const std::string& key)
    {
        auto fileName = key.substr(0, key.find('_'));
        utils::MakeStringLowerCase(fileName);

        return fileName;
    }
} // namespace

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

    for (auto index = 0uz; index < zone.m_script_strings.Count(); index++)
    {
        if (const auto* value = zone.m_script_strings.CValue(index))
            stream.WriteEntry("scriptstring", value);
    }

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
                if (auto fileName = LocalizeFileOfKey(asset->m_name); localizeFilesWritten.emplace(fileName).second)
                    stream.WriteEntry(*game->GetAssetTypeName(ASSET_TYPE_LOCALIZE_ENTRY), fileName);
            }

            continue;
        }

        if (filter.ShouldWriteAsset(*asset))
            stream.WriteEntry(*game->GetAssetTypeName(asset->m_type), filter.EntryName(*asset));
    }
}
