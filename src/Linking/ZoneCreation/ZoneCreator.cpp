#include "ZoneCreator.h"

#include "Game/IGame.h"
#include "Gdt/GdtLookup.h"
#include "IObjCompiler.h"
#include "IObjLoader.h"
#include "SearchPath/OutputPathFilesystem.h"

#include <algorithm>
#include <cassert>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace
{
    std::vector<std::uint8_t> HexProperty(const ZoneDefinitionProperties& properties, const std::string& key)
    {
        std::vector<std::uint8_t> bytes;
        const auto property = properties.m_properties.find(key);
        if (property == properties.m_properties.end())
            return bytes;

        const auto& value = property->second;
        for (auto i = 0uz; i + 1uz < value.size(); i += 2uz)
            bytes.emplace_back(static_cast<std::uint8_t>(std::stoul(value.substr(i, 2uz), nullptr, 16)));

        return bytes;
    }

    std::unique_ptr<Zone> CreateZone(const ZoneCreationContext& context, const GameId gameId)
    {
        auto zone = std::make_unique<Zone>(context.m_definition->m_name, 0, gameId, GamePlatform::PC);
        zone->m_timestamp = HexProperty(context.m_definition->m_properties, "timestamp");
        zone->m_signature = HexProperty(context.m_definition->m_properties, "signature");

        const auto [scriptDrawsBegin, scriptDrawsEnd] = context.m_definition->m_properties.m_properties.equal_range("scriptdraws");
        for (auto property = scriptDrawsBegin; property != scriptDrawsEnd; ++property)
        {
            const auto& value = property->second;
            const auto separator = value.find(' ');
            if (separator != std::string::npos)
                zone->m_script_draws.emplace(value.substr(0uz, separator), value.substr(separator + 1uz));
        }

        return zone;
    }

    std::vector<Gdt*> CreateGdtList(const ZoneCreationContext& context)
    {
        std::vector<Gdt*> gdtList;
        gdtList.reserve(context.m_gdt_files.size());
        for (const auto& gdt : context.m_gdt_files)
            gdtList.push_back(gdt.get());

        return gdtList;
    }

    void IgnoreReferencesFromAssets(ZoneCreationContext& context)
    {
        for (const auto& assetEntry : context.m_definition->m_assets)
        {
            if (!assetEntry.m_is_reference)
                continue;

            context.m_ignored_assets.m_entries.emplace_back(assetEntry.m_asset_type, assetEntry.m_asset_name, assetEntry.m_is_reference);
        }
    }
} // namespace

namespace zone_creator
{
    void InitLookup(const ZoneCreationContext& context, GdtLookup& lookup)
    {
        std::vector<const Gdt*> gdtFiles;
        gdtFiles.reserve(context.m_gdt_files.size());

        for (const auto& gdt : context.m_gdt_files)
        {
            gdtFiles.emplace_back(gdt.get());
        }

        lookup.Initialize(gdtFiles);
    }

    std::unique_ptr<Zone> CreateZoneForDefinition(GameId gameId, ZoneCreationContext& context)
    {
        auto zone = CreateZone(context, gameId);

        IgnoreReferencesFromAssets(context);
        IgnoredAssetLookup ignoredAssetLookup(context.m_ignored_assets);

        GdtLookup lookup;
        InitLookup(context, lookup);

        const auto* objCompiler = IObjCompiler::GetObjCompilerForGame(gameId);
        const auto* objLoader = IObjLoader::GetObjLoaderForGame(gameId);

        AssetCreatorCollection creatorCollection(*zone);
        ZoneDefinitionContext zoneDefinitionContext(*context.m_definition);
        AssetCreationContext creationContext(*zone, &creatorCollection, &ignoredAssetLookup);

        OutputPathFilesystem outDir(context.m_out_dir);
        OutputPathFilesystem cacheDir(context.m_cache_dir);
        objCompiler->ConfigureCreatorCollection(
            creatorCollection, *zone, zoneDefinitionContext, *context.m_asset_search_path, lookup, creationContext, outDir, cacheDir);
        objLoader->ConfigureCreatorCollection(creatorCollection, *zone, *context.m_asset_search_path, lookup);

        for (const auto& scriptString : context.m_definition->m_script_strings)
            zone->m_script_strings.AddOrGetScriptString(scriptString);

        auto scriptStringsAsset = context.m_definition->m_script_strings_assets.begin();
        const auto scriptStringsAssetEnd = context.m_definition->m_script_strings_assets.end();
        for (auto assetIndex = 0uz; assetIndex < context.m_definition->m_assets.size(); ++assetIndex)
        {
            for (; scriptStringsAsset != scriptStringsAssetEnd && scriptStringsAsset->m_asset_index <= assetIndex; ++scriptStringsAsset)
                creationContext.LoadUnreferencedAssetGeneric(scriptStringsAsset->m_asset_type, scriptStringsAsset->m_asset_name);

            const auto& assetEntry = context.m_definition->m_assets[assetIndex];
            const auto assetCountBefore = zone->m_pools.GetTotalAssetCount();
            auto* createdAsset = creationContext.LoadDependencyGeneric(assetEntry.m_asset_type, assetEntry.m_asset_name);

            if (!createdAsset)
                return nullptr;

            const auto* game = IGame::GetGameById(gameId);
            for (auto added = zone->m_pools.begin() + static_cast<std::ptrdiff_t>(assetCountBefore); added != zone->m_pools.end(); ++added)
            {
                const auto addedTypeName = game->GetAssetTypeName((*added)->m_type);
                if (addedTypeName && std::string_view(*addedTypeName) == "localize"
                    && std::ranges::find(zone->m_asset_list, *added) == zone->m_asset_list.end())
                    zone->m_asset_list.emplace_back(*added);
            }

            if (std::ranges::find(zone->m_asset_list, createdAsset) == zone->m_asset_list.end())
                zone->m_asset_list.emplace_back(createdAsset);

            ++zoneDefinitionContext.m_asset_index_in_definition;
        }

        for (; scriptStringsAsset != scriptStringsAssetEnd; ++scriptStringsAsset)
            creationContext.AddScriptStringsOfIgnoredAsset(scriptStringsAsset->m_asset_type, scriptStringsAsset->m_asset_name);

        creatorCollection.FinalizeZone(creationContext);

        return zone;
    }
} // namespace zone_creator
