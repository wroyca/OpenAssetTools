#pragma once

#include "Porting/AssetPorter.h"
#include "PortingTestUtils.h"
#include "StockTestUtils.h"

#include <catch2/catch_test_macros.hpp>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace stock_test
{
    using porting_test::Destination;
    using porting_test::LoadWrittenIwd;
    using porting_test::WriteAndLoad;

    struct StockPort
    {
        std::unique_ptr<Zone> m_zone;
        std::unique_ptr<ISearchPath> m_iwd;
    };

    template<typename SourceAsset_t>
    StockPort PortStockAssetsWithIwd(const GameId destinationGame,
                                     const char* sourceVariable,
                                     const char* destinationVariable,
                                     const std::string& zoneName,
                                     const std::vector<std::string>& stockNames,
                                     const std::vector<std::string>& assets,
                                     const std::function<void(Zone&)>& prepareSource)
    {
        const auto* sourceRoot = std::getenv(sourceVariable);
        const auto* destinationRoot = std::getenv(destinationVariable);
        if (!sourceRoot || !destinationRoot)
            SKIP(std::format("{} and {} must be set", sourceVariable, destinationVariable));

        const fs::path sourceZoneDirectory = fs::path(sourceRoot) / "zone" / "english";
        const fs::path destinationZoneDirectory = fs::path(destinationRoot) / "zone" / "english";

        std::vector<std::unique_ptr<Zone>> stockZones;
        std::vector<const Zone*> stockPointers;
        for (const auto& name : stockNames)
        {
            stockZones.emplace_back(LoadStockZone(destinationZoneDirectory, name));
            stockPointers.emplace_back(stockZones.back().get());
        }
        const auto stock = porting_test::ComparisonStock(stockPointers);

        Destination destination(destinationGame, "mod", true);
        {
            const auto resources = LoadResources(fs::path(sourceRoot) / "main");
            std::vector<std::unique_ptr<Zone>> dependencies;
            std::vector<const Zone*> dependencyPointers;
            for (const auto& name : DependencyZones(zoneName))
            {
                dependencies.emplace_back(LoadStockZone(sourceZoneDirectory, name));
                dependencyPointers.emplace_back(dependencies.back().get());
            }
            const auto source = LoadStockZone(sourceZoneDirectory, zoneName);
            prepareSource(*source);

            const porting::SourceScope scope(*source, dependencyPointers, resources.get());
            porting::AssetPorter porter(scope, destination.m_context, stock);
            for (const auto& asset : assets)
            {
                CAPTURE(asset);
                const auto result = porter.template Port<SourceAsset_t>(asset);
                if (!result)
                    FAIL(result.error());
            }
            porter.Complete();
        }

        auto zone = WriteAndLoad(destination);
        return StockPort{.m_zone = std::move(zone), .m_iwd = LoadWrittenIwd(destination)};
    }

    template<typename SourceAsset_t>
    std::unique_ptr<Zone> PortStockAssets(const GameId destinationGame,
                                          const char* sourceVariable,
                                          const char* destinationVariable,
                                          const std::string& zoneName,
                                          const std::vector<std::string>& stockNames,
                                          const std::vector<std::string>& assets,
                                          const std::function<void(Zone&)>& prepareSource)
    {
        return PortStockAssetsWithIwd<SourceAsset_t>(destinationGame, sourceVariable, destinationVariable, zoneName, stockNames, assets, prepareSource).m_zone;
    }

} // namespace stock_test
