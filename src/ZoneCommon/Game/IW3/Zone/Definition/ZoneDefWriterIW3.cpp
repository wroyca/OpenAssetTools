#include "ZoneDefWriterIW3.h"

#include "Game/IW3/IW3.h"
#include "Pool/GlobalAssetPool.h"

#include <algorithm>
#include <cctype>
#include <format>
#include <limits>
#include <map>
#include <ranges>
#include <string>
#include <string_view>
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

    std::string AssetName(const XAssetInfoGeneric& asset)
    {
        return asset.IsReference() ? asset.ReferencedAssetName() : asset.m_name;
    }

    void AddRumbleDependencies(const Zone& zone, const char* rumbleName, std::unordered_set<const XAssetInfoGeneric*>& dependencies)
    {
        if (!rumbleName || !*rumbleName)
            return;

        const auto* rumble = zone.m_pools.GetAsset<AssetRawFile>(std::format("rumble/{}", rumbleName));
        if (!rumble)
            return;

        dependencies.emplace(rumble);

        const auto* rawFile = rumble->Asset();
        if (!rawFile->buffer || rawFile->len <= 0)
            return;

        std::vector<std::string> values;
        std::string_view text(rawFile->buffer, static_cast<size_t>(rawFile->len));
        for (auto start = 0uz; start <= text.size();)
        {
            const auto end = std::min(text.find('\\', start), text.size());
            values.emplace_back(text.substr(start, end - start));
            start = end + 1uz;
        }

        for (auto index = 0uz; index + 1uz < values.size(); ++index)
        {
            if (values[index] != "lowRumbleFile" && values[index] != "highRumbleFile")
                continue;

            if (const auto* graph = zone.m_pools.GetAsset<AssetRawFile>(std::format("rumble/{}", values[index + 1uz])))
                dependencies.emplace(graph);
        }
    }

    std::unordered_map<const XAssetInfoGeneric*, std::vector<const XAssetInfoGeneric*>>
        WeaponsByFirstDependency(const Zone& zone, const std::vector<const XAssetInfoGeneric*>& assets)
    {
        std::unordered_map<const XAssetInfoGeneric*, std::vector<const XAssetInfoGeneric*>> result;

        std::unordered_multimap<std::string, const XAssetInfoGeneric*> techniqueSetsByName;
        for (const auto* asset : assets)
        {
            if (asset->m_type == ASSET_TYPE_TECHNIQUE_SET)
                techniqueSetsByName.emplace(AssetName(*asset), asset);
        }

        for (auto assetIndex = 0uz; assetIndex < assets.size(); ++assetIndex)
        {
            if (assets[assetIndex]->m_type != ASSET_TYPE_WEAPON)
                continue;

            std::unordered_set<const XAssetInfoGeneric*> dependencies;
            std::vector pending{assets[assetIndex]};
            while (!pending.empty())
            {
                const auto* asset = pending.back();
                pending.pop_back();
                for (const auto* dependency : asset->m_dependencies)
                {
                    if (dependencies.emplace(dependency).second)
                        pending.emplace_back(dependency);
                }

                for (const auto& reference : asset->m_indirect_asset_references)
                {
                    const auto* dependency = zone.m_pools.GetAssetOrAssetReference(reference.m_type, reference.m_name);
                    if (dependency && dependencies.emplace(dependency).second)
                        pending.emplace_back(dependency);
                }
            }

            std::vector<const XAssetInfoGeneric*> techniqueSets;
            for (const auto* dependency : dependencies)
            {
                if (dependency->m_type == ASSET_TYPE_TECHNIQUE_SET)
                    techniqueSets.emplace_back(dependency);
            }

            for (const auto* techniqueSet : techniqueSets)
            {
                const auto [begin, end] = techniqueSetsByName.equal_range(std::format("sm2/{}", AssetName(*techniqueSet)));
                for (const auto& sm2 : std::ranges::subrange(begin, end))
                    dependencies.emplace(sm2.second);
            }

            const auto* weapon = static_cast<const XAssetInfo<WeaponDef>*>(assets[assetIndex])->Asset();
            AddRumbleDependencies(zone, weapon->fireRumble, dependencies);
            AddRumbleDependencies(zone, weapon->meleeImpactRumble, dependencies);

            auto first = assetIndex;
            for (auto index = assetIndex; index > 0uz; --index)
            {
                const auto* asset = assets[index - 1uz];
                if (dependencies.contains(asset))
                    first = index - 1uz;
                else if (!asset->IsReference())
                    break;
            }

            if (first != assetIndex)
                result[assets[first]].emplace_back(assets[assetIndex]);
        }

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
    const auto weapons = WeaponsByFirstDependency(zone, listed);
    for (const auto* asset : listed)
    {
        if (const auto references = scriptStringsReferences.find(asset); references != scriptStringsReferences.end())
        {
            for (const auto* reference : references->second)
                stream.WriteEntry("scriptstrings", std::format("{},{}", *game->GetAssetTypeName(reference->m_type), reference->ReferencedAssetName()));
        }

        if (const auto assetWeapons = weapons.find(asset); assetWeapons != weapons.end())
        {
            for (const auto* weapon : assetWeapons->second)
                stream.WriteEntry("scriptstrings", std::format("{},{}", *game->GetAssetTypeName(weapon->m_type), weapon->m_name));
        }

        switch (asset->m_type)
        {
        case ASSET_TYPE_LOCALIZE_ENTRY:
            if (auto fileName = localizeFileOfKey(asset->m_name); localizeFilesWritten.emplace(fileName).second)
                stream.WriteEntry(*game->GetAssetTypeName(ASSET_TYPE_LOCALIZE_ENTRY), fileName);
            break;

        default:
            stream.WriteEntry(*game->GetAssetTypeName(asset->m_type), asset->m_name);
            break;
        }
    }
}
