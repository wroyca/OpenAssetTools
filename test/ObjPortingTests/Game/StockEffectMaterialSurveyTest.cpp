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
#include <map>
#include <memory>
#include <regex>
#include <string>
#include <vector>

namespace fs = std::filesystem;
using namespace porting_test;
using namespace stock_test;

namespace
{
    const std::regex EFFECT_TECHSETS("(^|_)effect|particle_cloud|distortion|unlit_add");

    std::string Classify(const std::string& error)
    {
        if (error.contains("which the destination namespace loads under that name"))
            return "protected name";
        if (error.contains("no zone of the destination stock contains"))
            return "missing technique set";
        if (error.contains("counterpart yet"))
            return "unsupported technique set";
        return "unsupported semantics";
    }

    template<typename SourceMaterialAsset_t>
    void SurveyEffectMaterials(const GameId destinationGame,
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
            for (const auto* material : source->m_pools.template PoolAssets<SourceMaterialAsset_t>())
            {
                if (material->IsReference())
                    continue;
                const auto* techset = material->Asset()->techniqueSet;
                if (!techset || !techset->name)
                    continue;
                std::string techsetName = techset->name;
                if (techsetName.starts_with(','))
                    techsetName.erase(0, 1);
                if (!std::regex_search(techsetName, EFFECT_TECHSETS))
                    continue;

                for (const auto* mode : {"rules", "namespace"})
                {
                    Destination alone(destinationGame, zoneName + "_effect");
                    porting::AssetPorter porter(scope, alone.m_context, std::string(mode) == "rules" ? rules : isolated);
                    const auto result = porter.template Port<SourceMaterialAsset_t>(material->m_name);
                    std::string reason;
                    if (!result)
                    {
                        reason = result.error();
                        if (const auto position = reason.find("\": "); position != std::string::npos)
                            reason = reason.substr(position + 3u);
                    }
                    std::cout << std::format("EFFECTSURVEY\t{}\t{}\t{}\t{}\t{}\t{}\t{}\n",
                                             zoneName,
                                             material->m_name,
                                             techsetName,
                                             mode,
                                             result ? "OK" : "FAIL",
                                             result ? "" : Classify(result.error()),
                                             reason);
                }
            }
        }
    }

    TEST_CASE("Stock IW3 effect materials survey", "[.stock][porting][iw3][iw4][material][effect][survey]")
    {
        SurveyEffectMaterials<IW3::AssetMaterial>(GameId::IW4,
                                                  "OAT_IW3_PATH",
                                                  "OAT_IW4_PATH",
                                                  IW3_ZONES,
                                                  {"code_post_gfx", "code_post_gfx_mp", "common_mp", "localized_common_mp", "localized_code_post_gfx_mp"});
    }

    TEST_CASE("Stock IW4 effect materials survey", "[.stock][porting][iw4][iw3][material][effect][survey]")
    {
        SurveyEffectMaterials<IW4::AssetMaterial>(GameId::IW3,
                                                  "OAT_IW4_PATH",
                                                  "OAT_IW3_PATH",
                                                  IW4_ZONES,
                                                  {"code_post_gfx", "code_post_gfx_mp", "common_mp", "localized_common_mp", "localized_code_post_gfx_mp"});
    }
} // namespace
