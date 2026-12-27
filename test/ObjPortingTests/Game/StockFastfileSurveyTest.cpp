#include "Game/IW3/IW3.h"
#include "Game/IW3IW4/Material/Iw4xTechniques.h"
#include "Game/IW3ToIW4/Fastfile/FastfileConversionIW3ToIW4.h"
#include "Game/IW3ToIW4/World/WorldConversionIW3ToIW4.h"
#include "Game/IW4/IW4.h"
#include "Porting/AssetPorter.h"
#include "Porting/BorrowedAssets.h"
#include "Porting/FastfileConversion.h"
#include "PortingTestUtils.h"
#include "StockTestUtils.h"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <iostream>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace fs = std::filesystem;

using namespace porting_test;
using namespace stock_test;

namespace
{
    std::string OneLine(std::string text)
    {
        std::ranges::replace(text, '\n', ' ');
        std::ranges::replace(text, '\t', ' ');
        return text;
    }

    std::string Joined(const std::vector<std::string>& path)
    {
        std::string text;
        for (const auto& step : path)
            text += (text.empty() ? "" : " > ") + step;
        return OneLine(text);
    }

    struct SurveyStock
    {
        std::unique_ptr<ISearchPath> m_resources;
        std::vector<std::unique_ptr<Zone>> m_zones;
        std::vector<const Zone*> m_pointers;
        std::vector<const Zone*> m_namespace;
        std::optional<porting::DestinationStock> m_stock;
    };

    SurveyStock LoadSurveyStock(const fs::path& destinationRoot)
    {
        const auto destinationDirectory = destinationRoot / "zone" / "english";
        SurveyStock stock;
        stock.m_resources = LoadIw4xResources(destinationRoot / "main");
        std::vector<const Zone*> zones;
        LoadIw4xStockZones(destinationDirectory, stock.m_zones, zones, {"patch_mp", "code_post_gfx", "code_post_gfx_mp", "common_mp", "localized_common_mp", "localized_code_post_gfx_mp"});
        auto iw4x = porting::iw3_iw4::CreateIw4xStockZone(porting::DestinationStock(zones));
        REQUIRE(iw4x);
        zones.emplace_back(stock.m_zones.emplace_back(std::move(*iw4x)).get());
        const auto namespaceZones = zones;
        for (const auto& name : {"mp_afghan", "mp_brecourt", "mp_rundown", "mp_subbase", "mp_terminal", "mp_underpass", "mp_estate"})
            zones.emplace_back(stock.m_zones.emplace_back(LoadStockZone(destinationDirectory, name)).get());
        AddAdmittedTechniques(destinationDirectory, stock.m_zones, zones);
        stock.m_stock.emplace(porting::DestinationStock(zones, stock.m_resources.get(), namespaceZones).WithCapabilities(porting::iw3_iw4::Iw4xRuntimeCapabilities()));
        stock.m_pointers = zones;
        stock.m_namespace = namespaceZones;
        return stock;
    }

    struct BorrowingStock
    {
        std::vector<std::unique_ptr<Zone>> m_zones;
        std::optional<porting::DestinationStock> m_stock;
    };

    std::optional<BorrowingStock> LoadBorrowingStock(const fs::path& destinationRoot, const SurveyStock& stock, const std::string& map)
    {
        const auto* value = std::getenv("OAT_SURVEY_BORROWS");
        if (!value)
            return std::nullopt;

        const auto* game = IGame::GetGameById(GameId::IW4);
        BorrowingStock borrowing;
        std::vector<const Zone*> lenders;
        std::vector<porting::BorrowRequest> requests;
        std::string text(value);
        for (auto start = 0uz; start < text.size();)
        {
            auto end = text.find(' ', start);
            if (end == std::string::npos)
                end = text.size();
            const auto entry = text.substr(start, end - start);
            start = end + 1u;
            const auto equals = entry.find('=');
            const auto colon = entry.find(':');
            const auto at = entry.rfind('@');
            REQUIRE(equals != std::string::npos);
            REQUIRE(colon != std::string::npos);
            REQUIRE(at != std::string::npos);
            if (entry.substr(0u, equals) != map)
                continue;
            const auto type = game->FindAssetTypeByName(entry.substr(equals + 1u, colon - equals - 1u));
            REQUIRE(type);
            const auto zoneName = entry.substr(at + 1u);
            requests.emplace_back(porting::BorrowRequest{*type, entry.substr(colon + 1u, at - colon - 1u), zoneName});
            if (std::ranges::none_of(lenders,
                                     [&zoneName](const Zone* zone)
                                     {
                                         return zone->m_name == zoneName;
                                     }))
                lenders.emplace_back(borrowing.m_zones.emplace_back(LoadStockZone(destinationRoot / "zone" / "english", zoneName)).get());
        }
        if (requests.empty())
            return std::nullopt;

        std::vector<asset_type_t> stockOnly;
        for (const auto* name : {"techniqueset", "pixelshader", "vertexshader", "vertexdecl"})
            stockOnly.emplace_back(*game->FindAssetTypeByName(name));
        auto borrowed = porting::CreateBorrowedZone(porting::DestinationStock(stock.m_pointers), lenders, requests, stockOnly);
        if (!borrowed)
            FAIL(borrowed.error());
        auto zones = stock.m_pointers;
        zones.emplace_back(borrowing.m_zones.emplace_back(std::move(*borrowed)).get());
        borrowing.m_stock.emplace(porting::DestinationStock(zones, stock.m_resources.get(), stock.m_namespace).WithCapabilities(porting::iw3_iw4::Iw4xRuntimeCapabilities()));
        return borrowing;
    }

    std::vector<std::string> ShardMaps(const fs::path& sourceDirectory)
    {
        auto shard = 0u, shardCount = 1u;
        if (const auto* value = std::getenv("OAT_SURVEY_SHARD"))
            REQUIRE(std::sscanf(value, "%u/%u", &shard, &shardCount) == 2);

        std::vector<std::string> maps;
        for (const auto& entry : fs::directory_iterator(sourceDirectory))
        {
            const auto stem = entry.path().stem().string();
            if (entry.path().extension() == ".ff" && stem.starts_with("mp_") && !stem.ends_with("_load"))
                maps.emplace_back(stem);
        }
        std::ranges::sort(maps);
        if (const auto* only = std::getenv("OAT_SURVEY_MAPS"))
            std::erase_if(maps,
                          [only](const std::string& map)
                          {
                              return !std::string(only).contains(map);
                          });

        std::vector<std::string> selected;
        for (auto index = 0uz; index < maps.size(); index++)
        {
            if (index % shardCount == shard)
                selected.emplace_back(maps[index]);
        }
        return selected;
    }

    struct SourceZones
    {
        std::unique_ptr<ISearchPath> m_resources;
        std::vector<std::unique_ptr<Zone>> m_dependencies;
        std::unique_ptr<Zone> m_map;

        [[nodiscard]] porting::SourceScope Scope() const
        {
            std::vector<const Zone*> dependencies;
            for (const auto& zone : m_dependencies)
                dependencies.emplace_back(zone.get());
            return porting::SourceScope(*m_map, dependencies, m_resources.get());
        }
    };

    SourceZones LoadSources(const fs::path& sourceRoot, const std::string& map)
    {
        const auto sourceDirectory = sourceRoot / "zone" / "english";
        SourceZones sources;
        sources.m_resources = LoadResources(sourceRoot / "main");
        for (const auto& name : DependencyZones(map))
            sources.m_dependencies.emplace_back(LoadStockZone(sourceDirectory, name));
        if (const auto* supplements = std::getenv("OAT_SURVEY_SUPPLEMENT_DIR"))
        {
            const auto supplement = std::format("iw3_supplement_{}", map.substr(3u));
            if (fs::exists(fs::path(supplements) / (supplement + ".ff")))
                sources.m_dependencies.emplace_back(LoadStockZone(supplements, supplement));
        }
        sources.m_map = LoadStockZone(sourceDirectory, map);
        return sources;
    }
} // namespace

TEST_CASE("IW3 stock fastfiles convert to IW4 as one dependency closure", "[.stock][survey][fastfile][zoneshard]")
{
    const auto* sourceRoot = std::getenv("OAT_IW3_PATH");
    const auto* destinationRoot = std::getenv("OAT_IW4_PATH");
    if (!sourceRoot || !destinationRoot)
        SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");
    const std::string prefix = std::getenv("OAT_SURVEY_MAP_PREFIX") ? std::getenv("OAT_SURVEY_MAP_PREFIX") : "mp_iw3_";
    const auto stock = LoadSurveyStock(destinationRoot);
    const auto* sourceGame = IGame::GetGameById(GameId::IW3);

    for (const auto& map : ShardMaps(fs::path(sourceRoot) / "zone" / "english"))
    {
        const auto destinationMap = prefix + map.substr(3u);
        Destination destination(GameId::IW4, destinationMap, true);
        porting::ConversionResult result;
        const auto borrowing = LoadBorrowingStock(destinationRoot, stock, map);
        {
            auto sources = LoadSources(sourceRoot, map);
            porting::AssetPorter porter(sources.Scope(), destination.m_context, borrowing ? *borrowing->m_stock : *stock.m_stock);
            porting::iw3_iw4::FastfileRequest request;
            request.m_source_map = map;
            request.m_destination_map = destinationMap;
            result = porting::iw3_iw4::ConvertFastfile(porter, *destination.m_zone, request);
        }

        std::map<std::string, unsigned> dispositions;
        std::map<std::string, unsigned> identities;
        for (const auto& asset : result.m_plan.Assets())
        {
            dispositions[porting::PlanDispositionName(asset.m_disposition)]++;
            if (asset.m_disposition == porting::PlanDisposition::CONVERT)
                identities[porting::PlanIdentityName(asset.m_identity)]++;
            if (asset.m_root)
                std::cout << std::format("FFROOT\t{}\t{}\t{}\t{}\n",
                                         map,
                                         sourceGame->GetAssetTypeName(asset.m_type).value_or("unknown"),
                                         OneLine(asset.m_name),
                                         porting::PlanIdentityName(asset.m_identity));
        }
        std::string planText = std::format("nodes {}", result.m_plan.Assets().size());
        for (const auto& [name, count] : dispositions)
            planText += std::format("\t{} {}", name, count);
        for (const auto& [name, count] : identities)
            planText += std::format("\t{} {}", name, count);
        std::cout << std::format("FFPLAN\t{}\t{}\n", map, planText);

        for (const auto& diagnostic : result.m_preflight)
            std::cout << std::format(
                "FFPREFLIGHT\t{}\t{}\t{}\t{}\n", map, porting::FailureKindName(diagnostic.m_kind), OneLine(diagnostic.m_message), Joined(diagnostic.m_path));
        for (const auto& entry : result.m_entries)
            std::cout << std::format("FFENTRY\t{}\t{}\t{}\t{}\t{}\t{}\t{}\n",
                                     map,
                                     sourceGame->GetAssetTypeName(entry.m_type).value_or("unknown"),
                                     OneLine(entry.m_name),
                                     entry.m_reference ? "reference" : "asset",
                                     porting::EntryOutcomeName(entry.m_outcome),
                                     OneLine(entry.m_destination_name),
                                     OneLine(entry.m_detail));
        for (const auto& capability : result.m_capabilities)
            std::cout << std::format("FFCAP\t{}\t{}\t{}\t{}\t{}\t{}\n",
                                     map,
                                     porting::RuntimeCapabilityName(capability.m_capability),
                                     capability.m_side == porting::RuntimeSide::GAMEPLAY ? "gameplay" : "renderer",
                                     capability.m_world ? "world" : "dependency",
                                     capability.m_checked_before_use ? "checked" : "unchecked",
                                     OneLine(capability.m_asset_name));
        for (auto i = 0uz; i < result.m_diagnostics.size(); i++)
            std::cout << std::format("FFDIAG\t{}\t{}\t{}\t{}\t{}\n",
                                     map,
                                     i,
                                     porting::FailureKindName(result.m_diagnostics[i].m_kind),
                                     OneLine(result.m_diagnostics[i].m_message),
                                     Joined(result.m_diagnostics[i].m_path));

        {
            Destination singletonDestination(GameId::IW4, destinationMap, true);
            auto sources = LoadSources(sourceRoot, map);
            porting::AssetPorter porter(sources.Scope(), singletonDestination.m_context, borrowing ? *borrowing->m_stock : *stock.m_stock);
            porting::iw3_iw4::FastfileRequest request;
            request.m_mode = porting::ConversionMode::ROOTS;
            request.m_roots = {
                {IW3::ASSET_TYPE_CLIPMAP_PVS, porting::iw3_iw4::WorldBspName(map)},
                {IW3::ASSET_TYPE_IMPACT_FX,   ""                                 },
            };
            request.m_destination_map = destinationMap;
            const auto singleton = porting::iw3_iw4::ConvertFastfile(porter, *singletonDestination.m_zone, request);
            if (singleton.m_success)
            {
                auto sourceEntries = 0u;
                if (const auto* table = sources.m_map->m_pools.GetAsset<IW3::AssetImpactFx>(""))
                {
                    for (auto row = 0u; row < 12u; row++)
                    {
                        for (const auto* effect : table->Asset()->table[row].nonflesh)
                            sourceEntries += effect ? 1u : 0u;
                        for (const auto* effect : table->Asset()->table[row].flesh)
                            sourceEntries += effect ? 1u : 0u;
                    }
                }
                sources = {};
                const auto loaded = WriteAndLoad(singletonDestination);
                auto entries = 0u;
                auto held = 0u;
                const auto* table = loaded->m_pools.GetAsset<IW4::AssetImpactFx>("");
                if (table)
                {
                    for (auto row = 0u; row < 15u; row++)
                    {
                        for (const auto* effect : table->Asset()->table[row].nonflesh)
                        {
                            entries += effect ? 1u : 0u;
                            held += effect && loaded->m_pools.GetAssetOrAssetReference(IW4::ASSET_TYPE_FX, effect->name) ? 1u : 0u;
                        }
                        for (const auto* effect : table->Asset()->table[row].flesh)
                        {
                            entries += effect ? 1u : 0u;
                            held += effect && loaded->m_pools.GetAssetOrAssetReference(IW4::ASSET_TYPE_FX, effect->name) ? 1u : 0u;
                        }
                    }
                }
                std::cout << std::format("FFSINGLETON\t{}\tOK\ttable {}\tsource entries {}\tdestination entries {}\theld {}\tworld errors {}\n",
                                         map,
                                         table ? "present" : "absent",
                                         sourceEntries,
                                         entries,
                                         held,
                                         porting::iw3_iw4::ValidateWorld(*loaded, destinationMap).size());
            }
            else
                std::cout << std::format("FFSINGLETON\t{}\tFAIL\t{}\t{}\t{}\n",
                                         map,
                                         porting::FailureKindName(singleton.m_diagnostics.front().m_kind),
                                         OneLine(singleton.m_diagnostics.front().m_message),
                                         Joined(singleton.m_diagnostics.front().m_path));
        }

        if (!result.m_preflight.empty())
        {
            Destination restDestination(GameId::IW4, destinationMap, true);
            auto sources = LoadSources(sourceRoot, map);
            porting::AssetPorter porter(sources.Scope(), restDestination.m_context, borrowing ? *borrowing->m_stock : *stock.m_stock);
            porting::iw3_iw4::FastfileRequest request;
            request.m_mode = porting::ConversionMode::ROOTS;
            request.m_destination_map = destinationMap;
            request.m_roots.emplace_back(IW3::ASSET_TYPE_CLIPMAP_PVS, porting::iw3_iw4::WorldBspName(map));
            auto skipped = 0u;
            for (const auto& asset : result.m_plan.Assets())
            {
                if (!asset.m_root || asset.m_zone_name != map)
                    continue;
                const auto refused = asset.m_disposition != porting::PlanDisposition::CONVERT
                                     || (asset.m_identity == porting::PlanIdentity::PUBLIC && !asset.m_detail.empty());
                if (refused)
                {
                    skipped++;
                    continue;
                }
                if (asset.m_type == IW3::ASSET_TYPE_CLIPMAP_PVS || asset.m_type == IW3::ASSET_TYPE_COMWORLD || asset.m_type == IW3::ASSET_TYPE_GAMEWORLD_MP
                    || asset.m_type == IW3::ASSET_TYPE_GFXWORLD || asset.m_name == std::format("maps/mp/{}.gsc", map))
                    continue;
                request.m_roots.emplace_back(asset.m_type, asset.m_name);
            }
            const auto rest = porting::iw3_iw4::ConvertFastfile(porter, *restDestination.m_zone, request);
            if (rest.m_success)
                std::cout << std::format("FFREST\t{}\tOK\troots {}\tskipped {}\n", map, request.m_roots.size(), skipped);
            else
                std::cout << std::format("FFREST\t{}\tFAIL\troots {}\tskipped {}\t{}\t{}\t{}\n",
                                         map,
                                         request.m_roots.size(),
                                         skipped,
                                         porting::FailureKindName(rest.m_diagnostics.front().m_kind),
                                         OneLine(rest.m_diagnostics.front().m_message),
                                         Joined(rest.m_diagnostics.front().m_path));
        }

        if (!result.m_success)
        {
            const auto& first = result.m_diagnostics.front();
            std::cout << std::format("FFRESULT\t{}\tFAIL\t{}\t{}\n", map, porting::FailureKindName(first.m_kind), OneLine(first.m_message));
            continue;
        }

        const auto loaded = WriteAndLoad(destination);
        const auto errors = porting::iw3_iw4::ValidateWorld(*loaded, destinationMap);
        auto unheld = 0u;
        for (const auto* asset : loaded->m_pools)
        {
            for (const auto* dependency : asset->m_dependencies)
            {
                if (loaded->m_pools.GetAssetOrAssetReference(dependency->m_type, dependency->m_name) != dependency)
                    unheld++;
            }
        }
        for (const auto& error : errors)
            std::cout << std::format("FFRELOADED\t{}\t{}\n", map, OneLine(error));
        std::cout << std::format("FFRESULT\t{}\t{}\tassets {}\tunheld dependencies {}\treload errors {}\n",
                                 map,
                                 errors.empty() && unheld == 0u ? "OK" : "INVALID",
                                 std::ranges::distance(loaded->m_pools.begin(), loaded->m_pools.end()),
                                 unheld,
                                 errors.size());
    }
}

TEST_CASE("IW3 stock fastfile entries convert to IW4 one at a time", "[.stock][survey][fastfile][alone][zoneshard]")
{
    const auto* sourceRoot = std::getenv("OAT_IW3_PATH");
    const auto* destinationRoot = std::getenv("OAT_IW4_PATH");
    if (!sourceRoot || !destinationRoot)
        SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");
    const auto stock = LoadSurveyStock(destinationRoot);
    const auto* sourceGame = IGame::GetGameById(GameId::IW3);

    for (const auto& map : ShardMaps(fs::path(sourceRoot) / "zone" / "english"))
    {
        const auto sources = LoadSources(sourceRoot, map);
        const auto scope = sources.Scope();
        std::vector<const XAssetInfoGeneric*> entries;
        for (const auto* asset : sources.m_map->m_pools)
        {
            if (!asset->IsReference())
                entries.emplace_back(asset);
        }
        std::ranges::sort(entries,
                          [](const XAssetInfoGeneric* a, const XAssetInfoGeneric* b)
                          {
                              return std::make_pair(a->m_type, a->m_name) < std::make_pair(b->m_type, b->m_name);
                          });

        for (const auto* entry : entries)
        {
            Destination destination(GameId::IW4, map + "_alone", true);
            porting::AssetPorter porter(scope, destination.m_context, *stock.m_stock);
            const auto ported = porter.Port(*entry);
            const auto diagnostic = ported ? porting::ConversionDiagnostic{} : porting::ClassifyFailure(ported.error());
            std::cout << std::format("FFALONE\t{}\t{}\t{}\t{}\t{}\t{}\n",
                                     map,
                                     sourceGame->GetAssetTypeName(entry->m_type).value_or("unknown"),
                                     OneLine(entry->m_name),
                                     ported ? "OK" : "FAIL",
                                     ported ? "" : porting::FailureKindName(diagnostic.m_kind),
                                     ported ? "" : OneLine(ported.error()));
        }
    }
}
