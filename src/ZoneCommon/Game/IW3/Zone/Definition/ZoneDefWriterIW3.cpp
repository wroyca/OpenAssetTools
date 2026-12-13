#include "ZoneDefWriterIW3.h"

#include "Game/IW3/IW3.h"
#include "Pool/GlobalAssetPool.h"

#include <algorithm>
#include <cctype>
#include <format>
#include <limits>
#include <map>
#include <unordered_map>
#include <unordered_set>
#include <vector>

using namespace IW3;

namespace
{
    std::unordered_map<const XAssetInfoGeneric*, std::vector<const XAssetInfoGeneric*>>
        ScriptStringsReferencesByAsset(const Zone& zone, const std::vector<const XAssetInfoGeneric*>& assets)
    {
        std::unordered_map<const XAssetInfoGeneric*, std::vector<const XAssetInfoGeneric*>> result;

        const auto references = zone.UnlistedReferences();
        if (references.empty())
            return result;

        constexpr auto noUser = std::numeric_limits<size_t>::max();
        const auto stringCount = zone.m_script_strings.Count();
        std::vector firstUser(stringCount, noUser);
        std::unordered_set<const XAssetInfoGeneric*> visited;
        for (auto assetIndex = 0uz; assetIndex < assets.size(); ++assetIndex)
        {
            std::vector pending{assets[assetIndex]};
            while (!pending.empty())
            {
                const auto* asset = pending.back();
                pending.pop_back();

                if (asset->IsReference() || !visited.emplace(asset).second)
                    continue;

                for (const auto scriptString : asset->m_used_script_strings)
                {
                    if (scriptString < stringCount && firstUser[scriptString] == noUser)
                        firstUser[scriptString] = assetIndex;
                }

                pending.insert(pending.end(), asset->m_dependencies.begin(), asset->m_dependencies.end());
            }
        }

        std::vector laterFirstUser(stringCount + 1, noUser);
        for (auto index = stringCount; index > 0; --index)
            laterFirstUser[index - 1] = std::min(laterFirstUser[index], firstUser[index - 1]);

        std::map<std::pair<size_t, size_t>, const XAssetInfoGeneric*> placed;
        const auto* globalPools = GameGlobalAssetPools::GetGlobalPoolsForGame(zone.m_game_id);
        for (const auto* reference : references)
        {
            const auto* referenced = globalPools->GetAsset(reference->m_type, reference->ReferencedAssetName());
            if (!referenced || referenced->IsReference() || !referenced->m_zone || referenced->m_zone == &zone)
                continue;

            auto earliest = noUser;
            for (const auto scriptString : referenced->m_used_script_strings)
            {
                const auto& value = referenced->m_zone->m_script_strings.Value(scriptString);
                if (value.empty())
                    continue;

                scr_string_t index;
                try
                {
                    index = zone.m_script_strings.GetScriptString(value);
                }
                catch (const std::runtime_error&)
                {
                    continue;
                }

                if (laterFirstUser[index + 1] != noUser && firstUser[index] > laterFirstUser[index + 1])
                    earliest = std::min<size_t>(earliest, index);
            }

            if (earliest != noUser)
                placed.emplace(std::make_pair(laterFirstUser[earliest + 1], earliest), reference);
        }

        for (const auto& [key, reference] : placed)
            result[assets[key.first]].emplace_back(reference);

        return result;
    }
} // namespace

void ZoneDefWriter::WriteMetaData(ZoneDefinitionOutputStream& stream, const Zone& zone) const {}

void ZoneDefWriter::WriteContent(ZoneDefinitionOutputStream& stream, const Zone& zone, const ZoneDefFilter& filter) const
{
    const auto* game = IGame::GetGameById(zone.m_game_id);

    const auto localizeFileOfKey = [](const std::string& key)
    {
        auto fileName = key.substr(0, key.find('_'));
        std::ranges::transform(fileName,
                               fileName.begin(),
                               [](const char c)
                               {
                                   return static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                               });
        return fileName;
    };

    const auto localizeListed = std::ranges::any_of(zone.m_asset_list,
                                                    [](const XAssetInfoGeneric* asset)
                                                    {
                                                        return asset->m_type == ASSET_TYPE_LOCALIZE_ENTRY;
                                                    });
    std::unordered_set<std::string> localizeFilesWritten;
    if (!localizeListed)
    {
        for (const auto* localizeEntry : zone.m_pools.PoolAssets<AssetLocalize>())
        {
            if (auto fileName = localizeFileOfKey(localizeEntry->m_name); localizeFilesWritten.emplace(fileName).second)
                stream.WriteEntry(*game->GetAssetTypeName(ASSET_TYPE_LOCALIZE_ENTRY), fileName);
        }
    }

    if (!zone.UnlistedReferences().empty())
        stream.WriteEntry("ignore", zone.UnlistedReferencesName());

    std::vector<const XAssetInfoGeneric*> assets;
    if (!zone.m_asset_list.empty())
        assets.assign(zone.m_asset_list.begin(), zone.m_asset_list.end());
    else
        assets.assign(zone.m_pools.begin(), zone.m_pools.end());

    std::vector<const XAssetInfoGeneric*> listed;
    std::unordered_set<const XAssetInfoGeneric*> written;
    for (const auto* asset : assets)
    {
        if (written.emplace(asset).second && filter.ShouldWriteAsset(*asset))
            listed.emplace_back(asset);
    }

    const auto scriptStringsReferences = ScriptStringsReferencesByAsset(zone, listed);
    for (const auto* asset : listed)
    {
        if (const auto references = scriptStringsReferences.find(asset); references != scriptStringsReferences.end())
        {
            for (const auto* reference : references->second)
                stream.WriteEntry("scriptstrings", std::format("{},{}", *game->GetAssetTypeName(reference->m_type), reference->ReferencedAssetName()));
        }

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
            if (auto fileName = localizeFileOfKey(asset->m_name); localizeFilesWritten.emplace(fileName).second)
                stream.WriteEntry(*game->GetAssetTypeName(ASSET_TYPE_LOCALIZE_ENTRY), fileName);
