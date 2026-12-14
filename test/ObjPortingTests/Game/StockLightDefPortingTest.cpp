#include "Asset/GeneratedResources.h"
#include "Game/IW3/IW3.h"
#include "Game/IW4/IW4.h"
#include "Image/IwiLoader.h"
#include "ImageTestUtils.h"
#include "Porting/AssetPorter.h"
#include "PortingTestUtils.h"
#include "SearchPath/IWD.h"
#include "SearchPath/SearchPaths.h"
#include "StockTestUtils.h"
#include "ZoneLoading.h"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <iostream>
#include <map>
#include <regex>
#include <sstream>
#include <string>
#include <vector>

using namespace porting_test;
using namespace stock_test;

namespace fs = std::filesystem;

namespace
{
    template<typename SourceLightDef_t, typename SourceLightDefAsset_t, typename DestinationLightDefAsset_t, typename DestinationImageAsset_t>
    void PortStock(const GameId sourceGame, const GameId destinationGame, const char* environmentVariable, const std::vector<std::string>& zones)
    {
        const auto* root = std::getenv(environmentVariable);
        if (!root)
            SKIP(std::format("{} is not set", environmentVariable));

        const fs::path zoneDirectory = fs::path(root) / "zone" / "english";
        const fs::path mainDirectory = fs::path(root) / "main";
        const auto destinationVersion = destinationGame == GameId::IW3 ? 6 : 8;

        auto lightDefCount = 0u;
        auto portedCount = 0u;
        std::map<std::string, unsigned> failures;
        std::map<std::string, std::unique_ptr<Zone>> dependencyZones;

        for (const auto& zoneName : zones)
        {
            CAPTURE(zoneName);
            std::vector<const Zone*> dependencies;
            for (const auto& dependencyName : DependencyZones(zoneName))
            {
                auto& dependency = dependencyZones[dependencyName];
                if (!dependency)
                    dependency = LoadStockZone(zoneDirectory, dependencyName);
                dependencies.emplace_back(dependency.get());
            }

            Destination destination(destinationGame, zoneName + "_ported", true);
            std::vector<std::string> ported;
            {
                auto source = LoadStockZone(zoneDirectory, zoneName);
                auto resources = LoadResources(mainDirectory);
                const porting::SourceScope scope(*source, dependencies, resources.get());

                for (const auto* lightDef : source->m_pools.template PoolAssets<SourceLightDefAsset_t>())
                {
                    if (lightDef->IsReference())
                        continue;

                    lightDefCount++;
                    Destination alone(destinationGame, zoneName + "_alone");
                    porting::AssetPorter porter(scope, alone.m_context);
                    const auto result = porter.template Port<SourceLightDefAsset_t>(lightDef->m_name);
                    if (result)
                    {
                        portedCount++;
                        ported.emplace_back(lightDef->m_name);
                    }
                    else
                    {
                        failures[Generalize(result.error())]++;
                    }
                }

                porting::AssetPorter porter(scope, destination.m_context);
                for (const auto& name : ported)
                    REQUIRE(porter.template Port<SourceLightDefAsset_t>(name));
                porter.Complete();
            }

            if (ported.empty())
                continue;

            const auto loadedZone = WriteAndLoad(destination);
            const auto iwd = LoadWrittenIwd(destination);
            for (const auto& name : ported)
            {
                CAPTURE(name);
                const auto* lightDef = loadedZone->m_pools.template GetAsset<DestinationLightDefAsset_t>(name);
                REQUIRE(lightDef);
                const auto* image = lightDef->Asset()->attenuation.image;
                REQUIRE(image);
                REQUIRE(loadedZone->m_pools.template GetAsset<DestinationImageAsset_t>(image->name)->Asset() == image);
                if (image->texture.loadDef->resourceSize != 0)
                    continue;

                const auto iwi = image_test::ReadAll(*iwd, std::format("images/{}.iwi", image->name));
                REQUIRE(iwi[3] == destinationVersion);
                std::istringstream stream(image_test::AsString(iwi));
                const auto loaded = image::LoadIwi(stream);
                REQUIRE(loaded);
                CHECK(loaded->m_texture->GetWidth() == image->width);
                CHECK(loaded->m_texture->GetHeight() == image->height);
            }
        }

        std::cout << std::format("{} -> {}: {} of {} light definitions ported\n",
                                 IGame::GetGameById(sourceGame)->GetShortName(),
                                 IGame::GetGameById(destinationGame)->GetShortName(),
                                 portedCount,
                                 lightDefCount);
        for (const auto& [error, count] : failures)
            std::cout << std::format("  {} x {}\n", count, error);
    }

    TEST_CASE("Stock IW3 light definitions port to IW4", "[.stock][porting][iw3][iw4][lightdef][iwi]")
    {
        PortStock<IW3::GfxLightDef, IW3::AssetLightDef, IW4::AssetLightDef, IW4::AssetImage>(GameId::IW3, GameId::IW4, "OAT_IW3_PATH", IW3_ZONES);
    }

    TEST_CASE("Stock IW4 light definitions port to IW3", "[.stock][porting][iw4][iw3][lightdef][iwi]")
    {
        PortStock<IW4::GfxLightDef, IW4::AssetLightDef, IW3::AssetLightDef, IW3::AssetImage>(GameId::IW4, GameId::IW3, "OAT_IW4_PATH", IW4_ZONES);
    }

    template<typename SourceImageAsset_t> void PortStockImages(const GameId sourceGame, const GameId destinationGame, const char* environmentVariable)
    {
        const auto* root = std::getenv(environmentVariable);
        if (!root)
            SKIP(std::format("{} is not set", environmentVariable));

        const fs::path zoneDirectory = fs::path(root) / "zone" / "english";
        const fs::path mainDirectory = fs::path(root) / "main";
        std::vector<std::string> zones;
        for (const auto& entry : fs::directory_iterator(zoneDirectory))
        {
            if (entry.path().extension() == ".ff")
                zones.emplace_back(entry.path().stem().string());
        }
        std::ranges::sort(zones);

        auto imageCount = 0u;
        auto portedCount = 0u;
        std::map<std::string, unsigned> failures;
        const auto resources = LoadResources(mainDirectory);
        for (const auto& zoneName : zones)
        {
            CAPTURE(zoneName);
            const auto source = LoadStockZone(zoneDirectory, zoneName);
            const porting::SourceScope scope(*source, {}, resources.get());
            for (const auto* image : source->m_pools.template PoolAssets<SourceImageAsset_t>())
            {
                if (image->IsReference())
                    continue;

                imageCount++;
                Destination alone(destinationGame, zoneName + "_image");
                porting::AssetPorter porter(scope, alone.m_context);
                const auto result = porter.template Port<SourceImageAsset_t>(image->m_name);
                if (result)
                    portedCount++;
                else
                    failures[Generalize(result.error())]++;
            }
        }

        std::cout << std::format("{} -> {}: {} of {} images ported\n",
                                 IGame::GetGameById(sourceGame)->GetShortName(),
                                 IGame::GetGameById(destinationGame)->GetShortName(),
                                 portedCount,
                                 imageCount);
        for (const auto& [error, count] : failures)
            std::cout << std::format("  {} x {}\n", count, error);
    }

    TEST_CASE("Stock IW3 images port to IW4", "[.stockimages][porting][iw3][iw4][image][iwi]")
    {
        PortStockImages<IW3::AssetImage>(GameId::IW3, GameId::IW4, "OAT_IW3_PATH");
    }

    TEST_CASE("Stock IW4 images port to IW3", "[.stockimages][porting][iw4][iw3][image][iwi]")
    {
        PortStockImages<IW4::AssetImage>(GameId::IW4, GameId::IW3, "OAT_IW4_PATH");
    }
} // namespace
