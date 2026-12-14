#include "Game/IW3/IW3.h"
#include "Game/IW4/IW4.h"
#include "Porting/AssetPorter.h"
#include "PortingTestUtils.h"
#include "StockTestUtils.h"

#include <catch2/catch_test_macros.hpp>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

namespace fs = std::filesystem;
using namespace porting_test;
using namespace stock_test;

namespace
{
    template<typename SourceFxAsset_t, typename DestinationFxAsset_t>
    void SurveyEffects(const GameId destinationGame,
                       const char* sourceVariable,
                       const char* destinationVariable,
                       const std::vector<std::string>& sourceZones,
                       const std::vector<std::string>& namespaceZones)
    {
        const auto* sourceRoot = std::getenv(sourceVariable);
        const auto* destinationRoot = std::getenv(destinationVariable);
        if (!sourceRoot || !destinationRoot)
            SKIP(std::format("{} and {} must be set", sourceVariable, destinationVariable));

        const fs::path sourceZoneDirectory = fs::path(sourceRoot) / "zone" / "english";
        const fs::path destinationZoneDirectory = fs::path(destinationRoot) / "zone" / "english";
        const auto resources = LoadResources(fs::path(sourceRoot) / "main");
        const auto destinationResources = LoadResources(fs::path(destinationRoot) / "main");

        std::vector<std::unique_ptr<Zone>> stockZones;
        std::vector<const Zone*> stockPointers;
        for (const auto& name : namespaceZones)
            stockPointers.emplace_back(stockZones.emplace_back(LoadStockZone(destinationZoneDirectory, name)).get());
        const auto rules = SurveyStock(ComparisonStock(stockPointers));
        const auto isolated = SurveyStock(porting::DestinationStock(stockPointers, destinationResources.get()));

        auto shardIndex = 0u;
        auto shardCount = 1u;
        if (const auto* shard = std::getenv("OAT_SURVEY_SHARD"))
        {
            const std::string text(shard);
            shardIndex = static_cast<unsigned>(std::stoul(text.substr(0, text.find('/'))));
            shardCount = static_cast<unsigned>(std::stoul(text.substr(text.find('/') + 1u)));
        }

        std::map<std::string, std::unique_ptr<Zone>> dependencyZones;
        for (auto zoneIndex = 0u; zoneIndex < sourceZones.size(); zoneIndex++)
        {
            if (zoneIndex % shardCount != shardIndex)
                continue;
            const auto& zoneName = sourceZones[zoneIndex];
            std::vector<const Zone*> dependencies;
            for (const auto& dependencyName : DependencyZones(zoneName))
            {
                auto& dependency = dependencyZones[dependencyName];
                if (!dependency)
                    dependency = LoadStockZone(sourceZoneDirectory, dependencyName);
                dependencies.emplace_back(dependency.get());
            }

            const auto source = LoadStockZone(sourceZoneDirectory, zoneName);
            const porting::SourceScope scope(*source, dependencies, resources.get());
            for (const auto* effect : source->m_pools.template PoolAssets<SourceFxAsset_t>())
            {
                if (effect->IsReference())
                    continue;

                for (const std::string mode : {"rules", "namespace", "private"})
                {
                    Destination alone(destinationGame, zoneName + "_fx");
                    porting::AssetPorter porter(scope, alone.m_context, mode == "rules" ? rules : isolated);
                    std::string error;
                    if (mode == "private")
                    {
                        if (const auto mapping = porter.template PortPrivate<SourceFxAsset_t>({effect->m_name}); !mapping)
                            error = mapping.error();
                    }
                    else if (const auto result = porter.template Port<SourceFxAsset_t>(effect->m_name); !result)
                        error = result.error();
                    auto copies = 0u;
                    auto references = 0u;
                    auto privateNames = 0u;
                    if (error.empty())
                    {
                        porter.Complete();
                        for (const auto* asset : alone.m_zone->m_pools.template PoolAssets<DestinationFxAsset_t>())
                        {
                            if (asset->IsReference())
                                references++;
                            else
                            {
                                copies++;
                                if (asset->m_name.contains("porting_"))
                                    privateNames++;
                            }
                        }
                    }
                    std::cout << std::format("FXPORT\t{}\t{}\t{}\t{}\t{}\t{}\t{}\t{}\n",
                                             zoneName,
                                             effect->m_name,
                                             mode,
                                             error.empty() ? "OK" : "FAIL",
                                             copies,
                                             error,
                                             references,
                                             privateNames);
                }
            }
        }
    }

    TEST_CASE("Stock IW3 effects survey", "[.stock][porting][iw3][iw4][fx][survey]")
    {
        SurveyEffects<IW3::AssetFx, IW4::AssetFx>(GameId::IW4,
                                                  "OAT_IW3_PATH",
                                                  "OAT_IW4_PATH",
                                                  IW3_ZONES,
                                                  {"code_post_gfx", "code_post_gfx_mp", "common_mp", "localized_common_mp", "localized_code_post_gfx_mp"});
    }

    TEST_CASE("Stock IW4 effects survey", "[.stock][porting][iw4][iw3][fx][survey]")
    {
        SurveyEffects<IW4::AssetFx, IW3::AssetFx>(GameId::IW3,
                                                  "OAT_IW4_PATH",
                                                  "OAT_IW3_PATH",
                                                  IW4_ZONES,
                                                  {"code_post_gfx", "code_post_gfx_mp", "common_mp", "localized_common_mp", "localized_code_post_gfx_mp"});
    }
} // namespace
