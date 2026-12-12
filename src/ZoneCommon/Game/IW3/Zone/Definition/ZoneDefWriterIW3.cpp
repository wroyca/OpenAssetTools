#include "ZoneDefWriterIW3.h"

#include "Game/IW3/IW3.h"

#include <unordered_set>
#include <vector>

using namespace IW3;

void ZoneDefWriter::WriteMetaData(ZoneDefinitionOutputStream& stream, const Zone& zone) const {}

void ZoneDefWriter::WriteContent(ZoneDefinitionOutputStream& stream, const Zone& zone, const ZoneDefFilter& filter) const
{
    const auto* game = IGame::GetGameById(zone.m_game_id);

    // Localized strings are all collected in one string file. So only add this to the zone file.
    auto localizePoolAssets = zone.m_pools.PoolAssets<AssetLocalize>();
    if (localizePoolAssets.begin() != localizePoolAssets.end())
        stream.WriteEntry(*game->GetAssetTypeName(ASSET_TYPE_LOCALIZE_ENTRY), zone.m_name);

    // References to assets of other zones that the zone doesn't list are
    // in an asset list of their own, for the linker to know them as such
    // without listing them either.
    if (!zone.UnlistedReferences().empty())
        stream.WriteEntry("ignore", zone.UnlistedReferencesName());

    std::vector<const XAssetInfoGeneric*> assets;
    if (!zone.m_asset_list.empty())
        assets.assign(zone.m_asset_list.begin(), zone.m_asset_list.end());
    else
        assets.assign(zone.m_pools.begin(), zone.m_pools.end());

    std::unordered_set<const XAssetInfoGeneric*> written;
    for (const auto* asset : assets)
    {
        if (!written.emplace(asset).second || !filter.ShouldWriteAsset(*asset))
            continue;

        switch (asset->m_type)
        {
        case ASSET_TYPE_LOCALIZE_ENTRY:
            break;

        default:
            stream.WriteEntry(*game->GetAssetTypeName(asset->m_type), asset->m_name);
            break;
        }
    }
}
