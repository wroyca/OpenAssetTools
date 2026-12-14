#include "Game/IW3/IW3.h"
#include "Game/IW3IW4/EntityString.h"
#include "Game/IW3IW4/Material/Iw4xTechniques.h"
#include "Game/IW3IW4/RawFileText.h"
#include "Game/IW3ToIW4/World/WorldConversionIW3ToIW4.h"
#include "Game/IW4/IW4.h"
#include "OatTestPaths.h"
#include "Porting/AssetPorter.h"
#include "Porting/RuntimeCapability.h"
#include "PortingTestUtils.h"
#include "StockTestUtils.h"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <fstream>
#include <iostream>
#include <regex>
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

    void Report(const std::string& map, const std::string& what, const std::string& text)
    {
        std::cout << std::format("WORLDPORT\t{}\t{}\t{}\n", map, what, OneLine(text));
    }
} // namespace

TEST_CASE("IW3 stock worlds convert to IW4 as one world", "[.stock][survey][world][zoneshard]")
{
    const auto* sourceRoot = std::getenv("OAT_IW3_PATH");
    const auto* destinationRoot = std::getenv("OAT_IW4_PATH");
    if (!sourceRoot || !destinationRoot)
        SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");
    const auto sourceDirectory = fs::path(sourceRoot) / "zone" / "english";
    const auto destinationDirectory = fs::path(destinationRoot) / "zone" / "english";
    const std::string prefix = std::getenv("OAT_SURVEY_MAP_PREFIX") ? std::getenv("OAT_SURVEY_MAP_PREFIX") : "mp_iw3_";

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

    const auto destinationResources = LoadIw4xResources(fs::path(destinationRoot) / "main");
    std::vector<std::unique_ptr<Zone>> stock;
    std::vector<const Zone*> stockZones;
    stockZones.emplace_back(stock.emplace_back(LoadStockZone(destinationDirectory, "patch_mp")).get());
    for (const auto& name : {"code_post_gfx", "code_post_gfx_mp", "common_mp", "localized_common_mp", "localized_code_post_gfx_mp"})
        stockZones.emplace_back(stock.emplace_back(LoadStockZone(destinationDirectory, name)).get());
    auto iw4x = porting::iw3_iw4::CreateIw4xStockZone(porting::DestinationStock(stockZones));
    if (!iw4x)
        FAIL(iw4x.error());
    stockZones.emplace_back(stock.emplace_back(std::move(*iw4x)).get());
    const auto namespaceZones = stockZones;
    for (const auto& name : {"mp_afghan", "mp_brecourt", "mp_rundown", "mp_subbase", "mp_terminal", "mp_underpass", "mp_estate"})
        stockZones.emplace_back(stock.emplace_back(LoadStockZone(destinationDirectory, name)).get());
    const auto destinationStock =
        porting::DestinationStock(stockZones, destinationResources.get(), namespaceZones).WithCapabilities(porting::iw3_iw4::Iw4xRuntimeCapabilities());

    auto index = 0u;
    for (const auto& map : maps)
    {
        if (index++ % shardCount != shard)
            continue;

        const auto destinationMap = prefix + map.substr(3u);
        Destination destination(GameId::IW4, destinationMap, true);
        {
            auto resources = LoadResources(fs::path(sourceRoot) / "main");
            std::vector<std::unique_ptr<Zone>> dependencyZones;
            std::vector<const Zone*> dependencies;
            for (const auto& name : DependencyZones(map))
                dependencies.emplace_back(dependencyZones.emplace_back(LoadStockZone(sourceDirectory, name)).get());
            auto zone = LoadStockZone(sourceDirectory, map);

            porting::AssetPorter porter(porting::SourceScope(*zone, dependencies, resources.get()), destination.m_context, destinationStock);
            const auto world = porting::iw3_iw4::PortWorld(porter, *destination.m_zone, map, destinationMap);
            if (!world)
            {
                Report(map, "result", world.error());
                continue;
            }
            for (const auto& requirement : porter.RuntimeRequirements())
                Report(map, "requirement", std::format("{} {}", porting::RuntimeCapabilityName(requirement.m_capability), requirement.m_asset_name));
        }

        const auto loaded = WriteAndLoad(destination);
        const auto errors = porting::iw3_iw4::ValidateWorld(*loaded, destinationMap);
        for (const auto& error : errors)
            Report(map, "reloaded", error);
        const auto* clipMap = loaded->m_pools.GetAsset<IW4::AssetClipMapMp>(porting::iw3_iw4::WorldBspName(destinationMap));
        const auto* gfxWorld = loaded->m_pools.GetAsset<IW4::AssetGfxWorld>(porting::iw3_iw4::WorldBspName(destinationMap));
        Report(map,
               "result",
               errors.empty() ? std::format("converted surfaces={} smodels={} brushModels={} dynEnts={},{}",
                                            gfxWorld->Asset()->surfaceCount,
                                            gfxWorld->Asset()->dpvs.smodelCount,
                                            clipMap->Asset()->numSubModels,
                                            clipMap->Asset()->dynEntCount[0],
                                            clipMap->Asset()->dynEntCount[1])
                              : std::format("invalid after reload ({} errors)", errors.size()));
    }
}

TEST_CASE("IW4 stock care package collision", "[.stock][survey][world][carepackage]")
{
    const auto* destinationRoot = std::getenv("OAT_IW4_PATH");
    if (!destinationRoot)
        SKIP("OAT_IW4_PATH must be set");
    const auto directory = fs::path(destinationRoot) / "zone" / "english";
    std::vector<std::string> maps;
    for (const auto& entry : fs::directory_iterator(directory))
    {
        const auto stem = entry.path().stem().string();
        if (entry.path().extension() == ".ff" && stem.starts_with("mp_") && !stem.ends_with("_load"))
            maps.emplace_back(stem);
    }
    std::ranges::sort(maps);
    const auto bounds = [](const IW4::Bounds& b)
    {
        return std::format("mid ({} {} {}) half ({} {} {})", b.midPoint.x, b.midPoint.y, b.midPoint.z, b.halfSize.x, b.halfSize.y, b.halfSize.z);
    };
    for (const auto& map : maps)
    {
        const auto zone = LoadStockZone(directory, map);
        const XAssetInfo<IW4::clipMap_t>* clip = nullptr;
        for (const auto* asset : zone->m_pools.PoolAssets<IW4::AssetClipMapMp>())
            if (!asset->IsReference())
                clip = asset;
        const XAssetInfo<IW4::GfxWorld>* gfx = nullptr;
        for (const auto* asset : zone->m_pools.PoolAssets<IW4::AssetGfxWorld>())
            if (!asset->IsReference())
                gfx = asset;
        if (!clip || !clip->Asset()->mapEnts || !gfx)
            continue;
        const auto& cm = *clip->Asset();
        const auto* ents = cm.mapEnts;
        const auto entities =
            porting::iw3_iw4::ParseEntityString(std::string_view(ents->entityString, static_cast<std::size_t>(std::max(ents->numEntityChars - 1, 0))));
        if (!entities)
            continue;
        std::cout << std::format("CAREPACKAGE\t{}\tmap\tsubmodels={} gfxModels={} triggers={} hulls={} slabs={} brushes={}\n",
                                 map,
                                 cm.numSubModels,
                                 gfx->Asset()->modelCount,
                                 ents->trigger.count,
                                 ents->trigger.hullCount,
                                 ents->trigger.slabCount,
                                 cm.numBrushes);
        for (const auto& crate : *entities)
        {
            const auto* targetname = crate.Last("targetname");
            if (!targetname || (*targetname != "care_package" && *targetname != "airdrop_crate"))
                continue;
            const auto* target = crate.Last("target");
            std::cout << std::format("CAREPACKAGE\t{}\tcrate\t{} model={} origin={} angles={}\n",
                                     map,
                                     *targetname,
                                     crate.Last("model") ? *crate.Last("model") : "",
                                     crate.Last("origin") ? *crate.Last("origin") : "",
                                     crate.Last("angles") ? *crate.Last("angles") : "");
            for (const auto& entity : *entities)
            {
                const auto* name = entity.Last("targetname");
                if (!target || !name || *name != *target)
                    continue;
                std::string keys;
                for (const auto& [key, value] : entity.m_properties)
                    keys += std::format("{}={} ", key, value);
                std::cout << std::format("CAREPACKAGE\t{}\tcollision\t{}\n", map, keys);
                const auto* model = entity.Last("model");
                if (!model || !model->starts_with('*'))
                    continue;
                const auto index = static_cast<unsigned>(std::stoul(model->substr(1)));
                if (index >= cm.numSubModels)
                    continue;
                const auto& cmodel = cm.cmodels[index];
                std::cout << std::format("CAREPACKAGE\t{}\tcmodel\t{} {} radius={} leaf contents={:#x} bounds {} node={} aabbs={}+{}\n",
                                         map,
                                         index,
                                         bounds(cmodel.bounds),
                                         cmodel.radius,
                                         cmodel.leaf.brushContents,
                                         bounds(cmodel.leaf.bounds),
                                         cmodel.leaf.leafBrushNode,
                                         cmodel.leaf.firstCollAabbIndex,
                                         cmodel.leaf.collAabbCount);
                if (index < static_cast<unsigned>(gfx->Asset()->modelCount))
                {
                    const auto& brushModel = gfx->Asset()->models[index];
                    std::cout << std::format("CAREPACKAGE\t{}\tgfxmodel\t{} {} writable {} radius={} surfaces={} start={}\n",
                                             map,
                                             index,
                                             bounds(brushModel.bounds),
                                             bounds(brushModel.writable.bounds),
                                             brushModel.radius,
                                             brushModel.surfaceCount,
                                             brushModel.startSurfIndex);
                }
                if (index < ents->trigger.count)
                    std::cout << std::format("CAREPACKAGE\t{}\ttrigger\t{} contents={:#x} hulls={}+{}\n",
                                             map,
                                             index,
                                             ents->trigger.models[index].contents,
                                             ents->trigger.models[index].firstHull,
                                             ents->trigger.models[index].hullCount);
                auto node = cmodel.leaf.leafBrushNode;
                if (node >= 0 && static_cast<unsigned>(node) < cm.leafbrushNodesCount)
                {
                    const auto& n = cm.leafbrushNodes[node];
                    std::cout << std::format(
                        "CAREPACKAGE\t{}\tnode\t{} axis={} count={} contents={:#x}\n", map, node, static_cast<int>(n.axis), n.leafBrushCount, n.contents);
                    if (n.leafBrushCount > 0)
                    {
                        for (auto b = 0; b < n.leafBrushCount; b++)
                        {
                            const auto brush = n.data.leaf.brushes[b];
                            const auto& cb = cm.brushes[brush];
                            std::cout << std::format("CAREPACKAGE\t{}\tbrush\t{} sides={} contents={:#x} {} glass={}\n",
                                                     map,
                                                     brush,
                                                     cb.numsides,
                                                     cm.brushContents[brush],
                                                     bounds(cm.brushBounds[brush]),
                                                     cb.glassPieceIndex);
                            for (auto a = 0; a < 2; a++)
                                for (auto c = 0; c < 3; c++)
                                {
                                    const auto m = cb.axialMaterialNum[a][c];
                                    std::cout << std::format(
                                        "CAREPACKAGE\t{}\tmaterial\t{}{} {} {} surface={:#x} contents={:#x} edges={} offset={} adjacent={}\n",
                                        map,
                                        a,
                                        c,
                                        m,
                                        m >= 0 && static_cast<unsigned>(m) < cm.numMaterials ? cm.materials[m].name : "?",
                                        m >= 0 && static_cast<unsigned>(m) < cm.numMaterials ? cm.materials[m].surfaceFlags : 0,
                                        m >= 0 && static_cast<unsigned>(m) < cm.numMaterials ? cm.materials[m].contents : 0,
                                        static_cast<int>(cb.edgeCount[a][c]),
                                        static_cast<int>(cb.firstAdjacentSideOffsets[a][c]),
                                        cb.baseAdjacentSide != nullptr);
                                }
                        }
                    }
                }
            }
        }
    }
}

TEST_CASE("IW4 stock worlds pass the world checks", "[.stock][survey][world][nativeworld]")
{
    const auto* destinationRoot = std::getenv("OAT_IW4_PATH");
    if (!destinationRoot)
        SKIP("OAT_IW4_PATH must be set");
    const auto directory = fs::path(destinationRoot) / "zone" / "english";
    std::vector<std::string> maps;
    for (const auto& entry : fs::directory_iterator(directory))
    {
        const auto stem = entry.path().stem().string();
        if (entry.path().extension() == ".ff" && stem.starts_with("mp_") && !stem.ends_with("_load"))
            maps.emplace_back(stem);
    }
    std::ranges::sort(maps);
    for (const auto& map : maps)
    {
        const auto zone = LoadStockZone(directory, map);
        if (!zone->m_pools.GetAsset<IW4::AssetGfxWorld>(porting::iw3_iw4::WorldBspName(map)))
            continue;
        const auto errors = porting::iw3_iw4::ValidateWorld(*zone, map);
        for (const auto& error : errors)
            Report(map, "native", error);
        Report(map, "nativeresult", std::format("{} errors", errors.size()));
    }
}

TEST_CASE("An IW3 map converted as one world loads as an IW4x user map", "[.ingame][world]")
{
    const auto* sourceRoot = std::getenv("OAT_IW3_PATH");
    const auto* destinationRoot = std::getenv("OAT_IW4_PATH");
    const auto* userMapRoot = std::getenv("OAT_INGAME_USERMAP_DIR");
    if (!sourceRoot || !destinationRoot || !userMapRoot)
        SKIP("OAT_IW3_PATH, OAT_IW4_PATH and OAT_INGAME_USERMAP_DIR must be set");
    const std::string sourceMap = std::getenv("OAT_INGAME_SOURCE_MAP") ? std::getenv("OAT_INGAME_SOURCE_MAP") : "mp_citystreets";
    const std::string destinationMap = std::getenv("OAT_INGAME_MAP") ? std::getenv("OAT_INGAME_MAP") : "mp_xwworld";
    const auto sourceDirectory = fs::path(sourceRoot) / "zone" / "english";
    const auto destinationDirectory = fs::path(destinationRoot) / "zone" / "english";

    const auto destinationResources = LoadIw4xResources(fs::path(destinationRoot) / "main");
    std::vector<std::unique_ptr<Zone>> stock;
    std::vector<const Zone*> stockZones;
    stockZones.emplace_back(stock.emplace_back(LoadStockZone(destinationDirectory, "patch_mp")).get());
    for (const auto& name : {"code_post_gfx", "code_post_gfx_mp", "common_mp", "localized_common_mp", "localized_code_post_gfx_mp"})
        stockZones.emplace_back(stock.emplace_back(LoadStockZone(destinationDirectory, name)).get());
    auto iw4x = porting::iw3_iw4::CreateIw4xStockZone(porting::DestinationStock(stockZones));
    if (!iw4x)
        FAIL(iw4x.error());
    stockZones.emplace_back(stock.emplace_back(std::move(*iw4x)).get());
    const auto namespaceZones = stockZones;
    for (const auto& name : {"mp_afghan", "mp_brecourt", "mp_rundown", "mp_subbase", "mp_terminal", "mp_underpass", "mp_estate"})
        stockZones.emplace_back(stock.emplace_back(LoadStockZone(destinationDirectory, name)).get());
    const auto destinationStock =
        porting::DestinationStock(stockZones, destinationResources.get(), namespaceZones).WithCapabilities(porting::iw3_iw4::Iw4xRuntimeCapabilities());

    Destination destination(GameId::IW4, destinationMap, true);
    {
        auto resources = LoadResources(fs::path(sourceRoot) / "main");
        std::vector<std::unique_ptr<Zone>> dependencyZones;
        std::vector<const Zone*> dependencies;
        for (const auto& name : DependencyZones(sourceMap))
            dependencies.emplace_back(dependencyZones.emplace_back(LoadStockZone(sourceDirectory, name)).get());
        auto zone = LoadStockZone(sourceDirectory, sourceMap);
        porting::AssetPorter porter(porting::SourceScope(*zone, dependencies, resources.get()), destination.m_context, destinationStock);
        const auto world = porting::iw3_iw4::PortWorld(porter, *destination.m_zone, sourceMap, destinationMap);
        if (!world)
            FAIL(world.error());
        for (const auto& requirement : porter.RuntimeRequirements())
            std::cout << std::format("INGAME\trequirement\t{}\t{}\n", porting::RuntimeCapabilityName(requirement.m_capability), requirement.m_asset_name);
    }

    const auto loaded = WriteAndLoad(destination);
    const auto errors = porting::iw3_iw4::ValidateWorld(*loaded, destinationMap);
    for (const auto& error : errors)
        std::cout << std::format("INGAME\treloaded\t{}\n", error);
    REQUIRE(errors.empty());

    const auto target = fs::path(userMapRoot) / destinationMap;
    fs::create_directories(target);
    fs::copy_file(
        oat::paths::GetTempDirectory("ObjPortingTests") / (destinationMap + ".ff"), target / (destinationMap + ".ff"), fs::copy_options::overwrite_existing);
    if (const auto* iwd = destination.m_out.GetMockedFile(destinationMap + ".iwd"))
    {
        std::ofstream stream(target / (destinationMap + ".iwd"), std::ios::binary);
        stream.write(reinterpret_cast<const char*>(iwd->m_data.data()), static_cast<std::streamsize>(iwd->m_data.size()));
    }
    const auto* level = loaded->m_pools.GetAsset<IW4::AssetRawFile>(std::format("maps/mp/{}.gsc", destinationMap));
    REQUIRE(level);
    const auto text = porting::iw3_iw4::Iw4RawFileText(*level->Asset());
    REQUIRE(text);
    std::smatch allies, axis;
    REQUIRE(std::regex_search(*text, allies, std::regex(R"re(game\[\s*"allies"\s*\]\s*=\s*"([^"]+)")re")));
    REQUIRE(std::regex_search(*text, axis, std::regex(R"re(game\[\s*"axis"\s*\]\s*=\s*"([^"]+)")re")));
    std::ofstream arena(target / (destinationMap + ".arena"), std::ios::binary);
    arena << "{\n";
    arena << std::format("  map \"{}\"\n", destinationMap);
    arena << std::format("  longname \"{}\"\n", destinationMap);
    arena << "  gametype \"dm war sd dom koth sab ctf dd oneflag gtnw\"\n";
    arena << std::format("  allieschar \"{}\"\n", allies[1].str());
    arena << std::format("  axischar \"{}\"\n", axis[1].str());
    if (allies[1].str().starts_with("iw3_"))
    {
        arena << "  environment \"iw3\"\n";
        arena << "  useteamzones \"true\"\n";
    }
    arena << "}\n";
}
