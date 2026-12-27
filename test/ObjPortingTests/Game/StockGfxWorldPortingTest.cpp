#include "ClipMapQueries.h"
#include "Game/IW3/IW3.h"
#include "Game/IW3IW4/EntityString.h"
#include "Game/IW3IW4/GfxWorldTransfer.h"
#include "Game/IW3IW4/LightingTransfer.h"
#include "Game/IW3IW4/Material/Iw4xTechniques.h"
#include "Game/IW3IW4/RawFileText.h"
#include "Game/IW3IW4/ScriptCompatibility.h"
#include "Game/IW3IW4/TriggerGeometry.h"
#include "Game/IW3IW4/WorldBrushPlan.h"
#include "Game/IW3IW4/WorldModelTransfer.h"
#include "Game/IW4/IW4.h"
#include "OatTestPaths.h"
#include "Porting/AssetPorter.h"
#include "PortingTestUtils.h"
#include "StockTestUtils.h"
#include "TriggerQueries.h"

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <iostream>
#include <limits>
#include <map>
#include <optional>
#include <random>
#include <set>
#include <string>
#include <tuple>
#include <vector>

using namespace porting_test;
using namespace stock_test;

namespace
{
    void Line(const std::string& map, const std::string& key, const std::string& value)
    {
        std::cout << std::format("GFXPORT\t{}\t{}\t{}\n", map, key, value);
    }

    std::string Reasons(const std::map<std::string, unsigned>& reasons)
    {
        std::string text;
        for (const auto& [reason, count] : reasons)
            text += std::format("{}[{}x] {}", text.empty() ? "" : " | ", count, reason);
        return text.empty() ? "-" : text;
    }

    std::string StripMarker(const std::string& name)
    {
        return name.starts_with(',') ? name.substr(1) : name;
    }

    const XAssetInfoGeneric* FindFull(const std::vector<const Zone*>& zones, const asset_type_t type, const std::string& name)
    {
        for (const auto* zone : zones)
        {
            const auto* asset = zone->m_pools.GetAsset(type, StripMarker(name));
            if (asset && !asset->IsReference())
                return asset;
        }
        return nullptr;
    }

    std::optional<std::string> VerifyWorld(const IW3::GfxWorld& source, const IW4::GfxWorld& world)
    {
        const auto& dpvs = world.dpvs;
        if (world.surfaceCount != static_cast<unsigned>(source.surfaceCount) || dpvs.staticSurfaceCount != source.dpvs.staticSurfaceCount
            || dpvs.smodelCount != source.dpvs.smodelCount || world.draw.vertexCount != source.vertexCount
            || world.draw.indexCount != static_cast<unsigned>(source.indexCount) || world.dpvsPlanes.cellCount != source.dpvsPlanes.cellCount)
            return "counts differ";
        if (dpvs.litOpaqueSurfsBegin != 0u || dpvs.litOpaqueSurfsEnd != dpvs.litTransSurfsBegin || dpvs.litTransSurfsEnd != dpvs.shadowCasterSurfsBegin
            || dpvs.shadowCasterSurfsEnd != dpvs.emissiveSurfsBegin || dpvs.emissiveSurfsEnd != dpvs.staticSurfaceCount)
            return "ranges aren't contiguous";
        for (auto i = 1u; i < dpvs.staticSurfaceCount; i++)
        {
            const auto sameRange = !(i == dpvs.litTransSurfsBegin || i == dpvs.shadowCasterSurfsBegin || i == dpvs.emissiveSurfsBegin);
            if (sameRange && dpvs.surfaces[i - 1].material->info.sortKey > dpvs.surfaces[i].material->info.sortKey)
                return std::format("surface {} breaks the sort order of its range", i);
        }
        std::vector<bool> seen(dpvs.staticSurfaceCount);
        for (auto i = 0u; i < dpvs.staticSurfaceCount; i++)
        {
            if (dpvs.sortedSurfIndex[i] >= dpvs.staticSurfaceCount || seen[dpvs.sortedSurfIndex[i]])
                return "the sorted surfaces aren't a permutation";
            seen[dpvs.sortedSurfIndex[i]] = true;
        }
        for (auto position = 0u; position < dpvs.staticSurfaceCount + dpvs.staticSurfaceCountNoDecal; position++)
        {
            const auto& from = source.dpvs.surfaces[source.dpvs.sortedSurfIndex[position]];
            const auto& to = dpvs.surfaces[dpvs.sortedSurfIndex[position]];
            if (from.tris.firstVertex != static_cast<int>(to.tris.firstVertex) || from.tris.triCount != to.tris.triCount
                || !std::equal(source.indices + from.tris.baseIndex,
                               source.indices + from.tris.baseIndex + 3u * from.tris.triCount,
                               world.draw.indices + to.tris.baseIndex))
                return std::format("sorted position {} names another surface's geometry", position);
        }
        auto nextIndex = 0u;
        for (auto i = 0u; i < static_cast<unsigned>(world.surfaceCount); i++)
        {
            if (dpvs.surfaces[i].tris.baseIndex != nextIndex)
                return std::format("surface {} doesn't continue the index buffer", i);
            nextIndex += 3u * dpvs.surfaces[i].tris.triCount;
        }
        if (nextIndex != world.draw.indexCount)
            return "the index buffer holds indices no surface draws";
        if (world.skyCount)
        {
            for (auto i = 0; i < world.skies[0].skySurfCount; i++)
            {
                const auto* material = dpvs.surfaces[dpvs.sortedSurfIndex[world.skies[0].skyStartSurfs[i]]].material;
                const auto* sourceMaterial = source.dpvs.surfaces[source.dpvs.sortedSurfIndex[source.skyStartSurfs[i]]].material;
                if (std::string(material->info.name).find(StripMarker(sourceMaterial->info.name)) == std::string::npos)
                    return std::format("sky start {} names {} instead of {}", i, material->info.name, sourceMaterial->info.name);
            }
        }
        for (auto l = 0u; l < world.primaryLightCount; l++)
        {
            const auto& geometry = world.shadowGeom[l];
            const auto& sourceGeometry = source.shadowGeom[l];
            if (geometry.surfaceCount != sourceGeometry.surfaceCount || geometry.smodelCount != sourceGeometry.smodelCount)
                return std::format("the shadow geometry of light {} changed its counts", l);
            std::multiset<std::pair<unsigned, unsigned>> expected, actual;
            for (auto s = 0u; s < geometry.surfaceCount; s++)
            {
                const auto& from = source.dpvs.surfaces[sourceGeometry.sortedSurfIndex[s]].tris;
                const auto& to = dpvs.surfaces[geometry.sortedSurfIndex[s]].tris;
                expected.emplace(static_cast<unsigned>(from.firstVertex), source.indices[from.baseIndex]);
                actual.emplace(to.firstVertex, world.draw.indices[to.baseIndex]);
                if (s > 0 && geometry.sortedSurfIndex[s - 1] >= geometry.sortedSurfIndex[s])
                    return std::format("the shadow geometry of light {} isn't ascending", l);
            }
            if (expected != actual)
                return std::format("the shadow geometry of light {} names other surfaces", l);
        }
        return std::nullopt;
    }
} // namespace

namespace
{
    std::string InnermostCause(const std::string& error)
    {
        static constexpr std::string_view MATERIAL = "Could not port IW3 material \"";
        const auto at = error.rfind(MATERIAL);
        if (at == std::string::npos)
            return error;
        const auto colon = error.find("\": ", error.find("of zone \"", at) + 9u);
        return colon == std::string::npos ? error.substr(at) : error.substr(colon + 3u);
    }

    std::pair<std::string, std::string> InnermostMaterial(const std::string& error, const std::vector<const Zone*>& zones)
    {
        static constexpr std::string_view MATERIAL = "Could not port IW3 material \"";
        const auto at = error.rfind(MATERIAL);
        if (at == std::string::npos)
            return {"-", "-"};
        const auto start = at + MATERIAL.size();
        const auto name = error.substr(start, error.find('"', start) - start);
        const auto* asset = FindFull(zones, IW3::ASSET_TYPE_MATERIAL, name);
        const auto* material = asset ? static_cast<const IW3::Material*>(asset->m_ptr) : nullptr;
        return {name, material && material->techniqueSet && material->techniqueSet->name ? material->techniqueSet->name : "-"};
    }
} // namespace

TEST_CASE("IW3 stock GfxWorlds convert to IW4", "[.stock][survey][gfxworld][zoneshard]")
{
    const auto* sourceRoot = std::getenv("OAT_IW3_PATH");
    const auto* destinationRoot = std::getenv("OAT_IW4_PATH");
    if (!sourceRoot || !destinationRoot)
        SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");
    const auto sourceDirectory = fs::path(sourceRoot) / "zone" / "english";
    const auto destinationDirectory = fs::path(destinationRoot) / "zone" / "english";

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

    const auto resources = LoadResources(fs::path(sourceRoot) / "main");
    const auto destinationResources = LoadResources(fs::path(destinationRoot) / "main");
    std::vector<std::unique_ptr<Zone>> stock;
    std::vector<const Zone*> stockZones;
    for (const auto& name : {"code_post_gfx", "code_post_gfx_mp", "common_mp", "localized_common_mp", "localized_code_post_gfx_mp"})
        stockZones.emplace_back(stock.emplace_back(LoadStockZone(destinationDirectory, name)).get());
    auto iw4x = porting::iw3_iw4::CreateIw4xStockZone(porting::DestinationStock(stockZones));
    if (!iw4x)
        FAIL(iw4x.error());
    stockZones.emplace_back(stock.emplace_back(std::move(*iw4x)).get());
    auto namespaceZones = stockZones;
    for (const auto& name : {"mp_afghan", "mp_brecourt", "mp_rundown", "mp_subbase", "mp_terminal", "mp_underpass", "mp_estate"})
        stockZones.emplace_back(stock.emplace_back(LoadStockZone(destinationDirectory, name)).get());
    AddAdmittedTechniques(destinationDirectory, stock, stockZones);
    const auto destinationStock =
        porting::DestinationStock(stockZones, destinationResources.get(), namespaceZones).WithCapabilities(porting::iw3_iw4::Iw4xRuntimeCapabilities());

    auto index = 0u;
    for (const auto& map : maps)
    {
        if (index++ % shardCount != shard)
            continue;

        std::vector<std::unique_ptr<Zone>> dependencyZones;
        std::vector<const Zone*> dependencies;
        for (const auto& name : DependencyZones(map))
            dependencies.emplace_back(dependencyZones.emplace_back(LoadStockZone(sourceDirectory, name)).get());
        const auto zone = LoadStockZone(sourceDirectory, map);
        std::vector<const Zone*> scopeZones{zone.get()};
        scopeZones.insert(scopeZones.end(), dependencies.begin(), dependencies.end());

        const XAssetInfo<IW3::GfxWorld>* found = nullptr;
        for (const auto* asset : zone->m_pools.PoolAssets<IW3::AssetGfxWorld>())
        {
            if (!asset->IsReference())
                found = asset;
        }
        REQUIRE(found);
        const auto& world = *found->Asset();

        const auto geometry = porting::iw3_iw4::CheckGfxWorldGeometry(world);
        const auto visibility = porting::iw3_iw4::CheckGfxWorldVisibility(world);
        const auto staticModels = porting::iw3_iw4::CheckGfxWorldStaticModels(world);
        const auto lightGrid = porting::iw3_iw4::CheckLightGrid(world.lightGrid, world.primaryLightCount);
        Line(map, "geometry", geometry ? *geometry : "representable");
        Line(map, "visibility", visibility ? *visibility : "representable");
        Line(map, "staticModels", staticModels ? *staticModels : "representable");
        Line(map, "lightGrid", lightGrid ? *lightGrid : "representable");
        Line(map,
             "dynEnts",
             std::format("gfxClients={},{} gfxWords={},{}",
                         world.dpvsDyn.dynEntClientCount[0],
                         world.dpvsDyn.dynEntClientCount[1],
                         world.dpvsDyn.dynEntClientWordCount[0],
                         world.dpvsDyn.dynEntClientWordCount[1]));

        std::set<const IW3::Material*> distinctMaterials;
        for (auto i = 0; i < world.surfaceCount; i++)
            distinctMaterials.emplace(world.dpvs.surfaces[i].material);
        auto convertedMaterials = 0u;
        std::map<std::string, unsigned> materialReasons;
        std::vector<const IW3::Material*> goodMaterials;
        std::map<const IW3::Material*, unsigned> destinationSamplersOf;
        for (const auto* material : distinctMaterials)
        {
            const auto* asset = FindFull(scopeZones, IW3::ASSET_TYPE_MATERIAL, material->info.name);
            if (!asset)
            {
                materialReasons["no source zone holds it"]++;
                continue;
            }
            Destination alone(GameId::IW4, map + "_material");
            porting::AssetPorter porter(porting::SourceScope(*zone, dependencies, resources.get()), alone.m_context, destinationStock);
            if (const auto result = porter.Port(*asset); result)
            {
                convertedMaterials++;
                goodMaterials.emplace_back(material);
                const auto* converted = static_cast<const IW4::Material*>((*result)->m_ptr);
                const auto destinationSamplers = porting::iw3_iw4::CustomSamplers(converted->techniqueSet);
                destinationSamplersOf.emplace(material, destinationSamplers);
                std::cout << std::format("GFXMATOK\t{}\t{}\tsort={} region={} water={} flags={:#x} samplers={}>{} techset={}\n",
                                         map,
                                         asset->m_name,
                                         material->info.sortKey,
                                         material->cameraRegion,
                                         porting::iw3_iw4::IsWaterMaterial(*material),
                                         material->info.gameFlags,
                                         porting::iw3_iw4::CustomSamplers(material->techniqueSet),
                                         destinationSamplers,
                                         converted->techniqueSet ? converted->techniqueSet->name : "-");
            }
            else
            {
                materialReasons[Generalize(result.error())]++;
                std::cout << std::format("GFXMATERIAL\t{}\t{}\t{}\n", map, asset->m_name, result.error());
                auto surfaces = 0u;
                for (auto i = 0; i < world.surfaceCount; i++)
                    surfaces += world.dpvs.surfaces[i].material == material ? 1u : 0u;
                std::cout << std::format("GFXINV\t{}\tworld\t{}\t{}\t{}\tsurfaces={}\n",
                                         map,
                                         asset->m_name,
                                         material->techniqueSet && material->techniqueSet->name ? material->techniqueSet->name : "-",
                                         InnermostCause(result.error()),
                                         surfaces);
            }
        }
        std::map<std::string, unsigned> noLightmapSampling;
        for (auto i = 0; i < world.surfaceCount; i++)
        {
            const auto& surface = world.dpvs.surfaces[i];
            const auto found = destinationSamplersOf.find(surface.material);
            if (found != destinationSamplersOf.end() && (found->second & porting::iw3_iw4::CUSTOM_SAMPLER_LIGHTMAPS)
                && static_cast<unsigned char>(surface.lightmapIndex) >= static_cast<unsigned>(world.lightmapCount))
                noLightmapSampling[std::format("{}@{}", surface.material->info.name, static_cast<unsigned char>(surface.lightmapIndex))]++;
        }
        std::string noLightmapText;
        for (const auto& [key, count] : noLightmapSampling)
            noLightmapText += std::format("{}:{} ", key, count);
        Line(map, "noLightmapSampling", noLightmapText.empty() ? std::string("-") : noLightmapText);
        Line(map, "materials", std::format("distinct={} converted={} reasons={}", distinctMaterials.size(), convertedMaterials, Reasons(materialReasons)));

        const IW3::MapEnts* entities = nullptr;
        for (const auto* asset : zone->m_pools.PoolAssets<IW3::AssetMapEnts>())
        {
            if (!asset->IsReference())
                entities = asset->Asset();
        }
        const porting::iw3_iw4::PublicWorldNames mapNames(entities, scopeZones);
        std::set<std::string> distinctModels;
        for (auto i = 0u; i < world.dpvs.smodelCount; i++)
            distinctModels.emplace(StripMarker(world.dpvs.smodelDrawInsts[i].model->name));
        auto convertedModels = 0u, privateModels = 0u, publicConflicts = 0u;
        std::set<std::string> goodModels;
        std::map<std::string, unsigned> modelReasons;
        std::string conflicts;
        for (const auto& name : distinctModels)
        {
            const auto stockHolds = !destinationStock.FindInNamespace(IW4::ASSET_TYPE_XMODEL, name).empty();
            const auto isPublic = mapNames.Names(name);
            if (stockHolds && !isPublic)
                privateModels++;
            if (stockHolds && isPublic)
            {
                publicConflicts++;
                conflicts += name + " ";
            }
            const auto* asset = FindFull(scopeZones, IW3::ASSET_TYPE_XMODEL, name);
            if (!asset)
            {
                modelReasons["no source zone holds it"]++;
                continue;
            }
            Destination alone(GameId::IW4, map + "_model");
            porting::AssetPorter porter(porting::SourceScope(*zone, dependencies, resources.get()), alone.m_context, destinationStock);
            std::optional<std::string> error;
            if (stockHolds && !isPublic)
            {
                if (auto result = porter.PortPrivate<IW3::AssetXModel>({asset->m_name}); !result)
                    error = result.error();
            }
            else if (auto result = porter.Port(*asset); !result)
                error = result.error();
            if (!error)
            {
                convertedModels++;
                goodModels.emplace(name);
            }
            else
            {
                modelReasons[Generalize(*error)]++;
                std::cout << std::format("GFXMODEL\t{}\t{}\t{}\n", map, name, *error);
                auto instances = 0u;
                for (auto i = 0u; i < world.dpvs.smodelCount; i++)
                    instances += StripMarker(world.dpvs.smodelDrawInsts[i].model->name) == name ? 1u : 0u;
                const auto [material, techset] = InnermostMaterial(*error, scopeZones);
                std::cout << std::format(
                    "GFXINV\t{}\tmodel\t{}\t{}\t{}\tinstances={} model={}\n", map, material, techset, InnermostCause(*error), instances, name);
            }
        }
        Line(map,
             "models",
             std::format("distinct={} converted={} private={} publicConflicts={} ({}) reasons={}",
                         distinctModels.size(),
                         convertedModels,
                         privateModels,
                         publicConflicts,
                         conflicts,
                         Reasons(modelReasons)));

        const auto portAndVerify =
            [&](const Zone& sourceZone, const std::vector<const Zone*>& sourceDependencies, const IW3::GfxWorld& sourceWorld, const std::string& key)
        {
            Destination destination(GameId::IW4, map);
            {
                porting::AssetPorter porter(porting::SourceScope(sourceZone, sourceDependencies, resources.get()), destination.m_context, destinationStock);
                const auto result = porter.Port<IW3::AssetGfxWorld>(world.name);
                if (!result)
                {
                    Line(map, key, result.error());
                    return false;
                }
                porter.Complete();
            }
            const auto loaded = WriteAndLoad(destination);
            const auto* converted = loaded->m_pools.GetAsset<IW4::AssetGfxWorld>(world.name);
            REQUIRE(converted);
            const auto verification = VerifyWorld(sourceWorld, *converted->Asset());
            const auto* record = loaded->m_pools.GetAsset<IW4::AssetRawFile>(std::format("iw4x/compatibility/iw3/world/{}", world.name));
            const auto& dpvs = converted->Asset()->dpvs;
            Line(map,
                 key,
                 std::format("converted fogTypesAllowed={} ranges=[{},{}) [{},{}) [{},{}) [{},{}) probes={} record={} verify={}",
                             static_cast<int>(converted->Asset()->fogTypesAllowed),
                             dpvs.litOpaqueSurfsBegin,
                             dpvs.litOpaqueSurfsEnd,
                             dpvs.litTransSurfsBegin,
                             dpvs.litTransSurfsEnd,
                             dpvs.shadowCasterSurfsBegin,
                             dpvs.shadowCasterSurfsEnd,
                             dpvs.emissiveSurfsBegin,
                             dpvs.emissiveSurfsEnd,
                             converted->Asset()->draw.reflectionProbeCount,
                             record ? "yes" : "no",
                             verification ? *verification : "ok"));
            CHECK(!verification);
            return true;
        };

        if (portAndVerify(*zone, dependencies, world, "full"))
            continue;

        std::set<const IW3::Material*> onUnlitSurfaces;
        for (auto i = 0; i < world.surfaceCount; i++)
        {
            if (static_cast<unsigned char>(world.dpvs.surfaces[i].lightmapIndex) >= static_cast<unsigned>(world.lightmapCount))
                onUnlitSurfaces.emplace(world.dpvs.surfaces[i].material);
        }
        const auto substitute = [&goodMaterials, &destinationSamplersOf, &onUnlitSurfaces](const IW3::Material* material) -> const IW3::Material*
        {
            if (!material || std::ranges::find(goodMaterials, material) != goodMaterials.end())
                return material;
            const auto unlit = onUnlitSurfaces.contains(material);
            for (const auto pass : {0, 1, 2})
            {
                for (const auto* candidate : goodMaterials)
                {
                    if (unlit && (destinationSamplersOf.at(candidate) & porting::iw3_iw4::CUSTOM_SAMPLER_LIGHTMAPS))
                        continue;
                    if ((pass == 2 || candidate->cameraRegion == material->cameraRegion) && (pass >= 1 || candidate->info.sortKey == material->info.sortKey))
                        return candidate;
                }
            }
            return nullptr;
        };
        const IW3::XModel* goodModel = nullptr;
        for (auto i = 0u; i < world.dpvs.smodelCount && !goodModel; i++)
        {
            if (goodModels.contains(StripMarker(world.dpvs.smodelDrawInsts[i].model->name)))
                goodModel = world.dpvs.smodelDrawInsts[i].model;
        }

        auto variant = CreateSourceZone(GameId::IW3, map + "_variant");
        auto* copy = variant->Memory().Alloc<IW3::GfxWorld>();
        *copy = world;
        std::vector<IW3::GfxSurface> surfaces(world.dpvs.surfaces, world.dpvs.surfaces + world.surfaceCount);
        std::vector<IW3::GfxStaticModelDrawInst> drawInsts(world.dpvs.smodelDrawInsts, world.dpvs.smodelDrawInsts + world.dpvs.smodelCount);
        std::vector<IW3::MaterialMemory> materialMemory(world.materialMemory, world.materialMemory + world.materialMemoryCount);
        auto substitutedMaterials = 0u, substitutedModels = 0u, impossible = 0u;
        for (auto& surface : surfaces)
        {
            const auto* replacement = substitute(surface.material);
            impossible += replacement ? 0u : 1u;
            substitutedMaterials += replacement != surface.material ? 1u : 0u;
            surface.material = const_cast<IW3::Material*>(replacement ? replacement : surface.material);
        }
        for (auto& entry : materialMemory)
        {
            const auto* replacement = substitute(entry.material);
            entry.material = const_cast<IW3::Material*>(replacement ? replacement : entry.material);
        }
        for (auto& draw : drawInsts)
        {
            if (goodModels.contains(StripMarker(draw.model->name)))
                continue;
            impossible += goodModel ? 0u : 1u;
            substitutedModels++;
            draw.model = const_cast<IW3::XModel*>(goodModel ? goodModel : draw.model);
        }
        copy->dpvs.surfaces = surfaces.data();
        copy->dpvs.smodelDrawInsts = drawInsts.data();
        copy->materialMemory = materialMemory.data();
        if (impossible)
        {
            Line(map, "variant", std::format("no substitute for {} references", impossible));
            continue;
        }
        variant->m_pools.AddAsset(IW3::ASSET_TYPE_GFXWORLD, world.name, copy, found->m_dependencies, {}, {});
        Line(map, "variantSubstitutions", std::format("materials={} models={}", substitutedMaterials, substitutedModels));
        portAndVerify(*variant, scopeZones, *copy, "variant");
    }
}

TEST_CASE("An IW3 map's converted worlds load as an IW4x user map", "[.ingame][gfxworld]")
{
    const auto* sourceRoot = std::getenv("OAT_IW3_PATH");
    const auto* destinationRoot = std::getenv("OAT_IW4_PATH");
    const auto* userMapRoot = std::getenv("OAT_INGAME_USERMAP_DIR");
    if (!sourceRoot || !destinationRoot || !userMapRoot)
        SKIP("OAT_IW3_PATH, OAT_IW4_PATH and OAT_INGAME_USERMAP_DIR must be set");
    const std::string sourceMap = std::getenv("OAT_INGAME_SOURCE_MAP") ? std::getenv("OAT_INGAME_SOURCE_MAP") : "mp_cargoship";
    const std::string destinationMap = std::getenv("OAT_INGAME_MAP") ? std::getenv("OAT_INGAME_MAP") : "mp_xwfix";
    const auto sourceBsp = std::format("maps/mp/{}.d3dbsp", sourceMap);
    const auto destinationBsp = std::format("maps/mp/{}.d3dbsp", destinationMap);
    const auto sourceDirectory = fs::path(sourceRoot) / "zone" / "english";
    const auto destinationDirectory = fs::path(destinationRoot) / "zone" / "english";

    const auto resources = LoadResources(fs::path(sourceRoot) / "main");
    const auto destinationResources = LoadResources(fs::path(destinationRoot) / "main");
    std::vector<std::unique_ptr<Zone>> stock;
    std::vector<const Zone*> stockZones;
    for (const auto& name : {"code_post_gfx", "code_post_gfx_mp", "common_mp", "localized_common_mp", "localized_code_post_gfx_mp"})
        stockZones.emplace_back(stock.emplace_back(LoadStockZone(destinationDirectory, name)).get());
    auto iw4x = porting::iw3_iw4::CreateIw4xStockZone(porting::DestinationStock(stockZones));
    REQUIRE(iw4x);
    stockZones.emplace_back(stock.emplace_back(std::move(*iw4x)).get());
    const auto namespaceZones = stockZones;
    for (const auto& name : {"mp_afghan", "mp_brecourt", "mp_rundown", "mp_subbase", "mp_terminal", "mp_underpass", "mp_estate"})
        stockZones.emplace_back(stock.emplace_back(LoadStockZone(destinationDirectory, name)).get());
    AddAdmittedTechniques(destinationDirectory, stock, stockZones);
    const auto destinationStock =
        porting::DestinationStock(stockZones, destinationResources.get(), namespaceZones).WithCapabilities(porting::iw3_iw4::Iw4xRuntimeCapabilities());

    std::vector<std::unique_ptr<Zone>> dependencyZones;
    std::vector<const Zone*> dependencies;
    for (const auto& name : DependencyZones(sourceMap))
        dependencies.emplace_back(dependencyZones.emplace_back(LoadStockZone(sourceDirectory, name)).get());
    const auto zone = LoadStockZone(sourceDirectory, sourceMap);
    std::vector<const Zone*> scopeZones{zone.get()};
    scopeZones.insert(scopeZones.end(), dependencies.begin(), dependencies.end());
    const auto* worldAsset = zone->m_pools.GetAsset<IW3::AssetGfxWorld>(sourceBsp);
    const auto* clipAsset = zone->m_pools.GetAsset<IW3::AssetClipMapPvs>(sourceBsp);
    const auto* entityAsset = zone->m_pools.GetAsset<IW3::AssetMapEnts>(sourceBsp);
    REQUIRE(worldAsset);
    REQUIRE(clipAsset);
    REQUIRE(entityAsset);
    const auto& world = *worldAsset->Asset();
    const auto& cm = *clipAsset->Asset();

    std::map<const void*, unsigned> destinationSamplers;
    const auto converts = [&](const XAssetInfoGeneric& asset)
    {
        Destination alone(GameId::IW4, destinationMap + "_probe");
        porting::AssetPorter porter(porting::SourceScope(*zone, dependencies, resources.get()), alone.m_context, destinationStock);
        const auto result = porter.Port(asset);
        if (result && asset.m_type == IW3::ASSET_TYPE_MATERIAL)
            destinationSamplers.emplace(asset.m_ptr, porting::iw3_iw4::CustomSamplers(static_cast<const IW4::Material*>((*result)->m_ptr)->techniqueSet));
        return result.has_value();
    };
    std::map<const void*, bool> good;
    const auto isGood = [&](const XAssetInfoGeneric* asset)
    {
        if (!asset)
            return false;
        const auto found = good.find(asset->m_ptr);
        if (found != good.end())
            return found->second;
        return good.emplace(asset->m_ptr, converts(*asset)).first->second;
    };

    const IW3::Material* fallbackMaterial = nullptr;
    std::map<const IW3::Material*, const IW3::Material*> materialSubstitutes;
    for (auto i = 0; i < world.surfaceCount; i++)
    {
        const auto* material = world.dpvs.surfaces[i].material;
        if (materialSubstitutes.contains(material))
            continue;
        const auto ok = isGood(FindFull(scopeZones, IW3::ASSET_TYPE_MATERIAL, material->info.name));
        materialSubstitutes.emplace(material, ok ? material : nullptr);
        if (ok && !fallbackMaterial && material->cameraRegion == IW3::CAMERA_REGION_LIT && material->info.sortKey == 4)
            fallbackMaterial = material;
    }
    REQUIRE(fallbackMaterial);
    auto substitutedMaterials = 0u;
    for (auto& [material, substitute] : materialSubstitutes)
    {
        if (substitute)
            continue;
        auto unlit = false;
        for (auto i = 0; i < world.surfaceCount; i++)
            unlit |= world.dpvs.surfaces[i].material == material
                     && static_cast<unsigned char>(world.dpvs.surfaces[i].lightmapIndex) >= static_cast<unsigned>(world.lightmapCount);
        for (const auto pass : {0, 1, 2})
        {
            for (const auto& [candidate, candidateSubstitute] : materialSubstitutes)
            {
                if (candidateSubstitute == candidate && destinationSamplers.contains(candidate)
                    && !(unlit && (destinationSamplers.at(candidate) & porting::iw3_iw4::CUSTOM_SAMPLER_LIGHTMAPS))
                    && (pass == 2 || candidate->cameraRegion == material->cameraRegion) && (pass >= 1 || candidate->info.sortKey == material->info.sortKey))
                {
                    substitute = candidate;
                    break;
                }
            }
            if (substitute)
                break;
        }
        REQUIRE(substitute);
        substitutedMaterials++;
        std::cout << std::format("INGAME\tmaterial\t{} -> {}\n", material->info.name, substitute->info.name);
    }

    const IW3::XModel* fallbackModel = nullptr;
    std::map<const IW3::XModel*, const IW3::XModel*> modelSubstitutes;
    for (auto i = 0u; i < world.dpvs.smodelCount; i++)
    {
        const auto* model = world.dpvs.smodelDrawInsts[i].model;
        if (modelSubstitutes.contains(model))
            continue;
        const auto ok = isGood(FindFull(scopeZones, IW3::ASSET_TYPE_XMODEL, model->name));
        modelSubstitutes.emplace(model, ok ? model : nullptr);
        if (ok && !fallbackModel)
            fallbackModel = model;
    }
    for (auto i = 0u; i < cm.numStaticModels; i++)
    {
        const auto* model = cm.staticModelList[i].xmodel;
        if (!modelSubstitutes.contains(model))
            modelSubstitutes.emplace(model, isGood(FindFull(scopeZones, IW3::ASSET_TYPE_XMODEL, model->name)) ? model : nullptr);
    }
    REQUIRE(fallbackModel);
    auto substitutedModels = 0u;
    for (auto& [model, substitute] : modelSubstitutes)
    {
        if (!substitute)
        {
            substitute = fallbackModel;
            substitutedModels++;
        }
    }

    auto variant = CreateSourceZone(GameId::IW3, sourceMap + "_ingame");
    auto& memory = variant->Memory();
    auto* worldCopy = memory.Alloc<IW3::GfxWorld>();
    *worldCopy = world;
    worldCopy->dpvs.surfaces = memory.Alloc<IW3::GfxSurface>(static_cast<std::size_t>(world.surfaceCount));
    for (auto i = 0; i < world.surfaceCount; i++)
    {
        worldCopy->dpvs.surfaces[i] = world.dpvs.surfaces[i];
        worldCopy->dpvs.surfaces[i].material = const_cast<IW3::Material*>(materialSubstitutes.at(world.dpvs.surfaces[i].material));
    }
    worldCopy->materialMemory = memory.Alloc<IW3::MaterialMemory>(static_cast<std::size_t>(world.materialMemoryCount));
    for (auto i = 0; i < world.materialMemoryCount; i++)
    {
        worldCopy->materialMemory[i] = world.materialMemory[i];
        if (const auto found = materialSubstitutes.find(world.materialMemory[i].material); found != materialSubstitutes.end())
            worldCopy->materialMemory[i].material = const_cast<IW3::Material*>(found->second);
    }
    worldCopy->dpvs.smodelDrawInsts = memory.Alloc<IW3::GfxStaticModelDrawInst>(world.dpvs.smodelCount);
    for (auto i = 0u; i < world.dpvs.smodelCount; i++)
    {
        worldCopy->dpvs.smodelDrawInsts[i] = world.dpvs.smodelDrawInsts[i];
        worldCopy->dpvs.smodelDrawInsts[i].model = const_cast<IW3::XModel*>(modelSubstitutes.at(world.dpvs.smodelDrawInsts[i].model));
    }
    variant->m_pools.AddAsset(IW3::ASSET_TYPE_GFXWORLD, sourceBsp, worldCopy, worldAsset->m_dependencies, {}, {});

    auto* clipCopy = memory.Alloc<IW3::clipMap_t>();
    *clipCopy = cm;
    clipCopy->mapEnts = nullptr;
    clipCopy->staticModelList = memory.Alloc<IW3::cStaticModel_s>(cm.numStaticModels);
    for (auto i = 0u; i < cm.numStaticModels; i++)
    {
        clipCopy->staticModelList[i] = cm.staticModelList[i];
        clipCopy->staticModelList[i].xmodel = const_cast<IW3::XModel*>(modelSubstitutes.at(cm.staticModelList[i].xmodel));
    }
    variant->m_pools.AddAsset(IW3::ASSET_TYPE_CLIPMAP_PVS, sourceBsp, clipCopy, clipAsset->m_dependencies, {}, {});

    Destination destination(GameId::IW4, destinationMap, true);
    auto& destinationMemory = destination.m_zone->Memory();

    std::string entities;
    const std::string_view entityText(entityAsset->Asset()->entityString, static_cast<std::size_t>(std::max(entityAsset->Asset()->numEntityChars - 1, 0)));
    std::string current;
    auto keep = false, inEntity = false;
    auto keptEntities = 0u;
    for (std::size_t i = 0; i < entityText.size(); i++)
    {
        const auto c = entityText[i];
        if (c == '{' && !inEntity)
        {
            inEntity = true;
            current = "{";
            continue;
        }
        if (!inEntity)
            continue;
        current.push_back(c);
        if (c == '"')
        {
            const auto end = entityText.find('"', i + 1u);
            current.append(entityText.substr(i + 1u, end - i));
            i = end;
            continue;
        }
        if (c != '}')
            continue;
        inEntity = false;
        std::string classname;
        auto brushModel = false;
        for (const auto& [key, value] : porting::iw3_iw4::EntityKeyValues(current))
        {
            if (key == "classname")
                classname = value;
            if (key == "model" && value.starts_with('*'))
                brushModel = true;
        }
        keep = !brushModel
               && (classname == "worldspawn" || classname == "mp_global_intermission" || classname.starts_with("mp_dm_spawn")
                   || classname.starts_with("mp_tdm_spawn") || classname == "info_player_start");
        if (keep)
        {
            entities += current + "\n";
            keptEntities++;
        }
    }
    auto* mapEnts = destinationMemory.Alloc<IW4::MapEnts>();
    mapEnts->name = destinationMemory.Dup(destinationBsp.c_str());
    mapEnts->entityString = destinationMemory.Dup(entities.c_str());
    mapEnts->numEntityChars = static_cast<int>(entities.size() + 1u);
    mapEnts->stages = destinationMemory.Alloc<IW4::Stage>();
    mapEnts->stages->name = destinationMemory.Dup("stage 0");
    mapEnts->stages->triggerIndex = 1024;
    mapEnts->stages->sunPrimaryLightIndex = 1;
    mapEnts->stageCount = 1;
    auto* mapEntsAsset = destination.m_zone->m_pools.AddAsset(IW4::ASSET_TYPE_MAP_ENTS, destinationBsp, mapEnts, {}, {}, {});

    const auto script = std::string("main()\n{\n\tmaps\\mp\\_load::main();\n}\n");
    auto* scriptFile = destinationMemory.Alloc<IW4::RawFile>();
    const auto scriptName = std::format("maps/mp/{}.gsc", destinationMap);
    scriptFile->name = destinationMemory.Dup(scriptName.c_str());
    scriptFile->len = static_cast<int>(script.size());
    scriptFile->data.buffer = destinationMemory.Dup(script.c_str());
    destination.m_zone->m_pools.AddAsset(IW4::ASSET_TYPE_RAWFILE, scriptName, scriptFile, {}, {}, {});

    {
        std::vector<const Zone*> variantScope{zone.get()};
        variantScope.insert(variantScope.end(), dependencies.begin(), dependencies.end());
        porting::AssetPorter porter(porting::SourceScope(*variant, variantScope, resources.get()), destination.m_context, destinationStock);
        REQUIRE(!porter.RenameMap(sourceMap, destinationMap));
        for (const auto type : {IW3::ASSET_TYPE_CLIPMAP_PVS, IW3::ASSET_TYPE_COMWORLD, IW3::ASSET_TYPE_GAMEWORLD_MP, IW3::ASSET_TYPE_GFXWORLD})
        {
            const auto result = porter.Port(type, sourceBsp);
            INFO((result ? std::string() : result.error()));
            REQUIRE(result);
        }
        porter.Complete();
        for (const auto& requirement : porter.RuntimeRequirements())
            std::cout << std::format("INGAME\trequirement\t{}\t{}\n", porting::RuntimeCapabilityName(requirement.m_capability), requirement.m_asset_name);
    }

    auto* clipMapAsset = destination.m_zone->m_pools.GetAsset<IW4::AssetClipMapMp>(destinationBsp);
    REQUIRE(clipMapAsset);
    clipMapAsset->Asset()->mapEnts = mapEnts;
    clipMapAsset->m_dependencies.emplace_back(mapEntsAsset);
    const auto* convertedWorld = destination.m_zone->m_pools.GetAsset<IW4::AssetGfxWorld>(destinationBsp);
    REQUIRE(convertedWorld);

    const auto loaded = WriteAndLoad(destination);
    REQUIRE(loaded->m_pools.GetAsset<IW4::AssetGfxWorld>(destinationBsp));
    REQUIRE(loaded->m_pools.GetAsset<IW4::AssetClipMapMp>(destinationBsp)->Asset()->mapEnts);

    const auto target = fs::path(userMapRoot) / destinationMap;
    fs::create_directories(target);
    fs::copy_file(
        oat::paths::GetTempDirectory("ObjPortingTests") / (destinationMap + ".ff"), target / (destinationMap + ".ff"), fs::copy_options::overwrite_existing);
    if (const auto* iwd = destination.m_out.GetMockedFile(destinationMap + ".iwd"))
    {
        std::ofstream stream(target / (destinationMap + ".iwd"), std::ios::binary);
        stream.write(reinterpret_cast<const char*>(iwd->m_data.data()), static_cast<std::streamsize>(iwd->m_data.size()));
    }
    for (auto i = 0; i < world.surfaceCount; i++)
    {
        const auto& surface = world.dpvs.surfaces[i];
        if (porting::iw3_iw4::IsWaterMaterial(*surface.material))
        {
            std::cout << std::format("INGAME\twater\t{} {} {} .. {} {} {} probe {}\n",
                                     surface.bounds[0][0],
                                     surface.bounds[0][1],
                                     surface.bounds[0][2],
                                     surface.bounds[1][0],
                                     surface.bounds[1][1],
                                     surface.bounds[1][2],
                                     static_cast<int>(surface.reflectionProbeIndex));
            break;
        }
    }
    for (auto i = 0u; i < world.dpvs.smodelCount; i += std::max(1u, world.dpvs.smodelCount / 6u))
    {
        const auto& draw = world.dpvs.smodelDrawInsts[i];
        std::cout << std::format(
            "INGAME\tsmodel\t{} {} {} {} {}\n", i, draw.model->name, draw.placement.origin[0], draw.placement.origin[1], draw.placement.origin[2]);
    }
    const auto& loadedClipMap = *loaded->m_pools.GetAsset<IW4::AssetClipMapMp>(destinationBsp)->Asset();
    REQUIRE(loaded->m_pools.GetAsset<IW4::AssetFxWorld>(destinationBsp));
    CHECK(loadedClipMap.dynEntCount[0] == cm.dynEntCount[0]);
    CHECK(loadedClipMap.dynEntCount[1] == cm.dynEntCount[1]);
    std::cout << std::format(
        "INGAME\tsummary\tmaterials substituted={} models substituted={} entities kept={} dynEnts={},{} surfaces={} smodels={} probes={} iwd={}\n",
        substitutedMaterials,
        substitutedModels,
        keptEntities,
        loadedClipMap.dynEntCount[0],
        loadedClipMap.dynEntCount[1],
        convertedWorld->Asset()->surfaceCount,
        convertedWorld->Asset()->dpvs.smodelCount,
        convertedWorld->Asset()->draw.reflectionProbeCount,
        destination.m_out.GetMockedFile(destinationMap + ".iwd") ? "yes" : "no");
}

namespace
{
    std::string GscVector(const float* point)
    {
        return std::format("( {:.2f}, {:.2f}, {:.2f} )", point[0], point[1], point[2]);
    }

    float BoundaryDistance(const std::vector<const IW3::cbrush_t*>& brushes, const float* point)
    {
        auto distance = std::numeric_limits<float>::infinity();
        for (const auto* brush : brushes)
            distance = std::min(distance, trigger_query::IW3BrushBoundaryDistance(*brush, point));
        return distance;
    }

    bool Contains(const std::vector<const IW3::cbrush_t*>& brushes, const float* point)
    {
        return std::ranges::any_of(brushes,
                                   [point](const IW3::cbrush_t* brush)
                                   {
                                       return trigger_query::IW3BrushContainsPoint(*brush, point);
                                   });
    }

    struct BrushProbe
    {
        std::optional<std::array<float, 3>> m_inside;
        std::optional<std::array<float, 3>> m_outside;
    };

    BrushProbe ProbeBrushes(const std::vector<const IW3::cbrush_t*>& brushes, const unsigned seed)
    {
        float low[3], high[3];
        for (auto axis = 0; axis < 3; axis++)
        {
            low[axis] = std::numeric_limits<float>::infinity();
            high[axis] = -std::numeric_limits<float>::infinity();
            for (const auto* brush : brushes)
            {
                low[axis] = std::min(low[axis], brush->mins[axis]);
                high[axis] = std::max(high[axis], brush->maxs[axis]);
            }
        }
        BrushProbe probe;
        std::mt19937 random(seed);
        for (auto attempt = 0u; attempt < 200000u && (!probe.m_inside || !probe.m_outside); attempt++)
        {
            const auto margin = attempt < 100000u ? 0.0f : 16.0f;
            std::array<float, 3> point{};
            for (auto axis = 0; axis < 3; axis++)
                point[axis] = std::uniform_real_distribution<float>(low[axis] - margin, high[axis] + margin)(random);
            if (BoundaryDistance(brushes, point.data()) <= 2.0f)
                continue;
            if (Contains(brushes, point.data()))
            {
                if (!probe.m_inside)
                    probe.m_inside = point;
            }
            else if (!probe.m_outside)
                probe.m_outside = point;
        }
        return probe;
    }

    std::vector<std::pair<std::array<float, 3>, std::array<float, 3>>>
        TopDownSegments(const IW3::clipMap_t& cm, const std::vector<unsigned>& brushIndices, const std::array<float, 3>& origin, const unsigned seed)
    {
        std::vector<const IW3::cbrush_t*> brushes;
        for (const auto index : brushIndices)
            brushes.emplace_back(&cm.brushes[index]);
        std::mt19937 random(seed);
        std::vector<std::pair<std::array<float, 3>, std::array<float, 3>>> segments;
        for (const auto* brush : brushes)
        {
            if (brush->contents == 0)
                continue;
            for (auto attempt = 0u; attempt < 20000u; attempt++)
            {
                const auto x = std::uniform_real_distribution<float>(brush->mins[0], brush->maxs[0])(random);
                const auto y = std::uniform_real_distribution<float>(brush->mins[1], brush->maxs[1])(random);
                const std::array<float, 3> below{x, y, brush->maxs[2] - 4.0f};
                const std::array<float, 3> above{x, y, brush->maxs[2] + 4.0f};
                if (trigger_query::IW3BrushContainsPoint(*brush, below.data()) && trigger_query::IW3BrushBoundaryDistance(*brush, below.data()) >= 0.5f
                    && !Contains(brushes, above.data()))
                {
                    std::array<float, 3> worldAbove = above, worldBelow = below;
                    for (auto axis = 0; axis < 3; axis++)
                    {
                        worldAbove[axis] += origin[axis];
                        worldBelow[axis] += origin[axis];
                    }
                    const float half[3]{};
                    if (clipmap_query::Trace(clipmap_query::IW3World{cm}, worldAbove.data(), worldBelow.data(), half, 0x2830011).m_fraction < 1.0f)
                        continue;
                    if (clipmap_query::TraceStaticModels(clipmap_query::IW3World{cm}, worldAbove.data(), worldBelow.data(), -1).m_fraction < 1.0f)
                        continue;
                    segments.emplace_back(above, below);
                    if (segments.size() == 3u)
                        return segments;
                }
            }
        }
        return segments;
    }

    std::string MapEntsDriverScript(const IW3::clipMap_t& cm,
                                    const std::vector<porting::iw3_iw4::MapEntity>& source,
                                    const std::vector<porting::iw3_iw4::MapEntity>& converted,
                                    const std::string& sourceMap)
    {
        std::string checks;
        std::map<std::string, unsigned> counts;
        for (auto i = 1uz; i < converted.size(); i++)
        {
            const auto classname = converted[i].Classname();
            if (classname != "script_struct")
                counts[classname]++;
        }
        checks += "xw_counts()\n{\n";
        for (const auto& [classname, count] : counts)
            checks += std::format("\txw_check( \"count {0}\", getentarray( \"{0}\", \"classname\" ).size == {1} );\n", classname, count);
        checks += "}\n\n";

        struct PlacedModel
        {
            std::vector<const IW3::cbrush_t*> m_brushes;
            std::array<float, 3> m_origin;
        };

        std::map<std::string, std::vector<PlacedModel>> placed;
        for (auto i = 1uz; i < source.size(); i++)
        {
            const auto inlineModel = porting::iw3_iw4::InlineModelOf(source[i]);
            if (!inlineModel || !*inlineModel || !porting::iw3_iw4::IsBrushTriggerClass(source[i].Classname()))
                continue;
            const auto brushIndices = porting::iw3_iw4::BrushModelBrushes(cm, **inlineModel);
            if (!brushIndices)
                continue;
            PlacedModel model{};
            for (const auto b : *brushIndices)
                model.m_brushes.emplace_back(&cm.brushes[b]);
            if (const auto* text = source[i].Last("origin"))
                REQUIRE(std::sscanf(text->c_str(), "%f %f %f", &model.m_origin[0], &model.m_origin[1], &model.m_origin[2]) == 3);
            placed[converted[i].Classname()].emplace_back(std::move(model));
        }
        const auto containing = [&placed](const std::string& classname, const std::array<float, 3>& point)
        {
            auto count = 0u;
            for (const auto& model : placed[classname])
            {
                const float local[3]{point[0] - model.m_origin[0], point[1] - model.m_origin[1], point[2] - model.m_origin[2]};
                count += Contains(model.m_brushes, local) ? 1u : 0u;
            }
            return count;
        };

        std::map<std::string, unsigned> classIndex;
        std::string triggers = "xw_triggers()\n{\n";
        std::string brushes = "xw_brushes()\n{\n";
        std::string data = "xw_data()\n{\n\tlevel.xw_pickups = [];\n\tlevel.xw_models = [];\n\tlevel.xw_trigger_points = [];\n";
        std::set<std::string> models;
        auto triggerTests = 0u, brushTests = 0u;
        for (auto i = 1uz; i < converted.size(); i++)
        {
            const auto classname = converted[i].Classname();
            const auto index = classIndex[classname]++;
            if (classname.starts_with("weapon_"))
                data += std::format("\tlevel.xw_pickups[ level.xw_pickups.size ] = \"{}\";\n", classname);
            if (classname == "script_model")
            {
                if (const auto* model = converted[i].Last("model"); model && models.emplace(*model).second)
                    data += std::format("\tlevel.xw_models[ level.xw_models.size ] = \"{}\";\n", *model);
            }

            const auto inlineModel = porting::iw3_iw4::InlineModelOf(source[i]);
            if (!inlineModel || !*inlineModel)
                continue;
            std::vector<unsigned> treeBrushes;
            const auto& leaf = cm.cmodels[**inlineModel].leaf;
            if (leaf.brushContents != 0 && leaf.leafBrushNode >= 0)
                clipmap_query::CollectLeafBrushes(clipmap_query::IW3World{cm}, static_cast<unsigned>(leaf.leafBrushNode), treeBrushes);
            const std::optional<std::vector<unsigned>> brushIndices =
                porting::iw3_iw4::IsBrushTriggerClass(source[i].Classname())
                    ? porting::iw3_iw4::BrushModelBrushes(cm, **inlineModel).value_or(std::vector<unsigned>{})
                    : treeBrushes;
            if (brushIndices->empty())
                continue;
            std::vector<const IW3::cbrush_t*> modelBrushes;
            for (const auto b : *brushIndices)
                modelBrushes.emplace_back(&cm.brushes[b]);
            std::array<float, 3> origin{};
            if (const auto* text = source[i].Last("origin"))
                REQUIRE(std::sscanf(text->c_str(), "%f %f %f", &origin[0], &origin[1], &origin[2]) == 3);
            const auto world = [&origin](std::array<float, 3> point)
            {
                for (auto axis = 0; axis < 3; axis++)
                    point[axis] += origin[axis];
                return point;
            };
            if (const auto* angles = source[i].Last("angles"); angles && *angles != "0 0 0")
                continue;
            if (porting::iw3_iw4::IsBrushTriggerClass(source[i].Classname()))
            {
                const auto probe = ProbeBrushes(modelBrushes, static_cast<unsigned>(i));
                if (probe.m_inside)
                {
                    triggers += std::format("\txw_inside( \"{}\", {}, {}, {} );\n",
                                            classname,
                                            index,
                                            GscVector(world(*probe.m_inside).data()),
                                            containing(classname, world(*probe.m_inside)));
                    triggerTests++;
                    if (classname == "trigger_multiple")
                        data += std::format("\tlevel.xw_trigger_points[ level.xw_trigger_points.size ] = {};\n", GscVector(world(*probe.m_inside).data()));
                }
                if (probe.m_outside)
                {
                    triggers += std::format("\txw_outside( \"{}\", {}, {}, {} );\n",
                                            classname,
                                            index,
                                            GscVector(world(*probe.m_outside).data()),
                                            containing(classname, world(*probe.m_outside)));
                    triggerTests++;
                }
                continue;
            }
            if (const auto segments = TopDownSegments(cm, *brushIndices, origin, static_cast<unsigned>(i)); !segments.empty())
            {
                brushes += "\tlevel.xw_hit = 0;\n";
                for (const auto& [above, below] : segments)
                    brushes += std::format(
                        "\txw_collision( \"{}\", {}, {}, {} );\n", classname, index, GscVector(world(above).data()), GscVector(world(below).data()));
                brushes += std::format(
                    "\txw_check( \"{0} {1} collision\", level.xw_hit > 0 );\n\txw_log( \"{0} {1} blocks \" + level.xw_hit + \" of {2} probe segments\" );\n",
                    classname,
                    index,
                    segments.size());
                brushTests++;
            }
        }
        triggers += "}\n\n";
        brushes += "}\n\n";
        data += std::format("\tlevel.xw_expected_checks = {};\n}}\n\n", counts.size() + triggerTests + brushTests);

        return std::format(R"(main()
{{
	level.xw_failures = 0;
	level.xw_checks = 0;
	xw_counts();
	xw_triggers();
	xw_brushes();
	xw_data();
	xw_log( "map {} checks=" + level.xw_checks + " of " + level.xw_expected_checks + " failures=" + level.xw_failures );
	level thread xw_late();
	maps\mp\_load::main();
}}

xw_late()
{{
	wait 5;
	classes = [];
	classes[ classes.size ] = "trigger_multiple";
	classes[ classes.size ] = "trigger_use";
	classes[ classes.size ] = "trigger_use_touch";
	classes[ classes.size ] = "trigger_hurt";
	classes[ classes.size ] = "trigger_radius";
	classes[ classes.size ] = "script_brushmodel";
	classes[ classes.size ] = "script_model";
	text = "";
	for ( i = 0; i < classes.size; i++ )
		text = text + " " + classes[ i ] + "=" + getentarray( classes[ i ], "classname" ).size;
	xw_log( "after the gametype started:" + text );
}}

xw_log( text )
{{
	printConsole( "XW " + text + "\n" );
	logPrint( "XW " + text + "\n" );
}}

xw_check( name, ok )
{{
	level.xw_checks++;
	if ( ok )
		return;
	level.xw_failures++;
	xw_log( "FAIL " + name );
}}

xw_touching( classname, point )
{{
	probe = spawn( "script_origin", point );
	ents = getentarray( classname, "classname" );
	found = [];
	for ( i = 0; i < ents.size; i++ )
	{{
		if ( ents[ i ] isTouching( probe ) )
			found[ found.size ] = i;
	}}
	probe delete();
	return found;
}}

xw_inside( classname, index, point, expected )
{{
	found = xw_touching( classname, point );
	xw_check( classname + " " + index + " inside, in " + expected + " of its class", found.size == expected );
	if ( found.size != expected )
		xw_log( "detail " + classname + " " + index + " inside " + point + " touches " + found.size );
}}

xw_outside( classname, index, point, expected )
{{
	found = xw_touching( classname, point );
	xw_check( classname + " " + index + " outside, in " + expected + " of its class", found.size == expected );
	if ( found.size != expected )
		xw_log( "detail " + classname + " " + index + " outside " + point + " touches " + found.size );
}}

xw_collision( classname, index, start, end )
{{
	ents = getentarray( classname, "classname" );
	others = getentarray( "script_model", "classname" );
	for ( i = 0; i < others.size; i++ )
		others[ i ] notSolid();
	blocked = physicsTrace( start, end );
	playerBlocked = playerPhysicsTrace( start, end );
	found = [];
	for ( i = 0; i < ents.size; i++ )
	{{
		ents[ i ] notSolid();
		open = physicsTrace( start, end );
		playerOpen = playerPhysicsTrace( start, end );
		ents[ i ] solid();
		if ( blocked[ 2 ] > open[ 2 ] + 1 || playerBlocked[ 2 ] > playerOpen[ 2 ] + 1 )
			found[ found.size ] = i;
	}}
	for ( i = 0; i < others.size; i++ )
		others[ i ] solid();
	if ( found.size >= 1 )
		level.xw_hit++;
	if ( found.size == 0 )
		xw_log( "detail " + classname + " " + index + " from " + start + " to " + end + " stops at " + blocked + " and " + playerBlocked + " with or without any " + classname + ", every script_model non-solid" );
}}

)",
                           sourceMap)
               + checks + triggers + brushes + data;
    }
} // namespace

namespace
{
    char INGAME_DESTRUCTIBLE_TYPES[] = R"(#include maps\mp\_destructible;
#using_animtree( "vehicles" );

makeType( destructibleType )
{
	infoIndex = getInfoIndex( destructibleType );
	if ( infoIndex >= 0 )
	{
		return infoIndex;
	}

	switch( destructibleType )
	{
		case "xw_sedan_silv":
			xw_sedan( "silv" );
			break;
		case "xw_sedan_red":
			xw_sedan( "red" );
			break;
	}

	infoIndex = getInfoIndex( destructibleType );
	assert( infoIndex >= 0 );
	return infoIndex;
}

getInfoIndex( destructibleType )
{
	if ( !isdefined( level.destructible_type ) )
		return -1;
	if ( level.destructible_type.size == 0 )
		return -1;

	for( i = 0 ; i < level.destructible_type.size ; i++ )
	{
		if ( destructibleType == level.destructible_type[ i ].v[ "type" ] )
			return i;
	}

	return -1;
}

xw_sedan( color )
{
	destructible_create( "xw_sedan_" + color, 150, undefined, 32, "no_melee" );
		destructible_loopfx( "tag_hood_fx", "smoke/car_damage_whitesmoke", 0.4 );
	destructible_state( undefined, "vehicle_80s_sedan1_" + color + "_destructible_mp", 120, undefined, 32, "no_melee" );
		destructible_loopfx( "tag_hood_fx", "smoke/car_damage_blacksmoke", 0.4 );
		destructible_sound( "fire_vehicle_flareup_med" );
		destructible_loopsound( "fire_vehicle_med" );
		destructible_healthdrain( 15, 0.25 );
	destructible_state( undefined, "vehicle_80s_sedan1_" + color + "_destructible_mp", 200, undefined, 32, "no_melee" );
		destructible_fx( "tag_death_fx", "props/car_glass_large", false );
		destructible_sound( "car_explode" );
		destructible_explode( 3000, 4000, 300, 20, 200 );
		destructible_anim( %vehicle_80s_sedan1_destroy, #animtree, "setanimknob" );
	destructible_state( undefined, "vehicle_80s_sedan1_" + color + "_destroyed", undefined, 32, "no_melee" );
	destructible_part( "tag_hood", "vehicle_80s_sedan1_" + color + "_hood", undefined, undefined, undefined, undefined, 1.0, 2.0 );
	destructible_part( "tag_door_left_front", "vehicle_80s_sedan1_" + color + "_door_LF", undefined, undefined, undefined, undefined, 1.0, 1.0 );
	destructible_part( "tag_glass_front", "vehicle_80s_sedan1_glass_F", 30 );
		destructible_state( "tag_glass_front_d", "vehicle_80s_sedan1_glass_F_dam", 40 );
		destructible_fx( "tag_glass_front_fx", "props/car_glass_large" );
		destructible_sound( "veh_glass_break_large" );
		destructible_state( undefined );
	destructible_part( "tag_light_left_front", "vehicle_80s_sedan1_" + color + "_light_LF", 15, undefined, undefined, undefined, 0.5 );
		destructible_fx( "tag_light_left_front", "props/car_glass_headlight" );
		destructible_sound( "veh_glass_break_small" );
		destructible_state( "tag_light_left_front_d", "vehicle_80s_sedan1_" + color + "_light_LF_dam" );
	destructible_part( "tag_mirror_left", "vehicle_80s_sedan1_" + color + "_mirror_L", 30, undefined, undefined, undefined, undefined, 1.0 );
		destructible_physics();
}
)";
} // namespace

namespace
{
    constexpr auto INGAME_GLOBAL_EFFECTS_TABLE = R"(main()
{
	startDelay = randomfloatrange( -12, -8 );
	global_FX( "xw_barrel_origin", "xw_barrel_fire", "props/barrel_fire_top", startDelay, "fire_barrel_small" );
	global_FX( "xw_glow_origin", "xw_glow", "misc/floodlight_yellow", startDelay );
	global_FX( "xw_fluor_origin", "xw_fluor", "misc/fluorescent_glow", 2 );
}

)";
} // namespace

TEST_CASE("An IW3 map's converted map entities load and behave as an IW4x user map", "[.ingame][mapents]")
{
    const auto* sourceRoot = std::getenv("OAT_IW3_PATH");
    const auto* destinationRoot = std::getenv("OAT_IW4_PATH");
    const auto* userMapRoot = std::getenv("OAT_INGAME_USERMAP_DIR");
    if (!sourceRoot || !destinationRoot || !userMapRoot)
        SKIP("OAT_IW3_PATH, OAT_IW4_PATH and OAT_INGAME_USERMAP_DIR must be set");
    const std::string sourceMap = std::getenv("OAT_INGAME_SOURCE_MAP") ? std::getenv("OAT_INGAME_SOURCE_MAP") : "mp_citystreets";
    const std::string destinationMap = std::getenv("OAT_INGAME_MAP") ? std::getenv("OAT_INGAME_MAP") : "mp_xwents";
    const auto scriptMode = std::getenv("OAT_INGAME_SCRIPTS") && std::string(std::getenv("OAT_INGAME_SCRIPTS")) == "1";
    const auto realScripts = scriptMode && std::getenv("OAT_INGAME_REAL_SCRIPTS") && std::string(std::getenv("OAT_INGAME_REAL_SCRIPTS")) == "1";
    const auto destructibleMode = scriptMode && std::getenv("OAT_INGAME_DESTRUCTIBLES") && std::string(std::getenv("OAT_INGAME_DESTRUCTIBLES")) == "1";
    const auto globalEffectsMode = scriptMode && !realScripts && std::getenv("OAT_INGAME_GLOBALFX") && std::string(std::getenv("OAT_INGAME_GLOBALFX")) == "1";
    const auto sourceBsp = std::format("maps/mp/{}.d3dbsp", sourceMap);
    const auto destinationBsp = std::format("maps/mp/{}.d3dbsp", destinationMap);
    const auto sourceDirectory = fs::path(sourceRoot) / "zone" / "english";
    const auto destinationDirectory = fs::path(destinationRoot) / "zone" / "english";

    const auto resources = LoadResources(fs::path(sourceRoot) / "main");
    const auto destinationResources = scriptMode ? LoadIw4xResources(fs::path(destinationRoot) / "main") : LoadResources(fs::path(destinationRoot) / "main");
    std::vector<std::unique_ptr<Zone>> stock;
    std::vector<const Zone*> stockZones;
    if (scriptMode)
        LoadIw4xStockZones(destinationDirectory, stock, stockZones, {"patch_mp", "code_post_gfx", "code_post_gfx_mp", "common_mp", "localized_common_mp", "localized_code_post_gfx_mp"});
    else
    {
        for (const auto& name : {"code_post_gfx", "code_post_gfx_mp", "common_mp", "localized_common_mp", "localized_code_post_gfx_mp"})
            stockZones.emplace_back(stock.emplace_back(LoadStockZone(destinationDirectory, name)).get());
    }
    auto iw4x = porting::iw3_iw4::CreateIw4xStockZone(porting::DestinationStock(stockZones));
    REQUIRE(iw4x);
    stockZones.emplace_back(stock.emplace_back(std::move(*iw4x)).get());
    const auto namespaceZones = stockZones;
    for (const auto& name : {"mp_afghan", "mp_brecourt", "mp_rundown", "mp_subbase", "mp_terminal", "mp_underpass", "mp_estate"})
        stockZones.emplace_back(stock.emplace_back(LoadStockZone(destinationDirectory, name)).get());
    AddAdmittedTechniques(destinationDirectory, stock, stockZones);
    const auto destinationStock =
        porting::DestinationStock(stockZones, destinationResources.get(), namespaceZones).WithCapabilities(porting::iw3_iw4::Iw4xRuntimeCapabilities());

    std::vector<std::unique_ptr<Zone>> dependencyZones;
    std::vector<const Zone*> dependencies;
    for (const auto& name : DependencyZones(sourceMap))
        dependencies.emplace_back(dependencyZones.emplace_back(LoadStockZone(sourceDirectory, name)).get());
    const auto zone = LoadStockZone(sourceDirectory, sourceMap);
    std::vector<const Zone*> scopeZones{zone.get()};
    scopeZones.insert(scopeZones.end(), dependencies.begin(), dependencies.end());
    const auto* worldAsset = zone->m_pools.GetAsset<IW3::AssetGfxWorld>(sourceBsp);
    const auto* clipAsset = zone->m_pools.GetAsset<IW3::AssetClipMapPvs>(sourceBsp);
    const auto* entityAsset = zone->m_pools.GetAsset<IW3::AssetMapEnts>(sourceBsp);
    REQUIRE(worldAsset);
    REQUIRE(clipAsset);
    REQUIRE(entityAsset);
    const auto& world = *worldAsset->Asset();
    const auto& cm = *clipAsset->Asset();

    std::map<const void*, unsigned> destinationSamplers;
    const auto converts = [&](const XAssetInfoGeneric& asset)
    {
        Destination alone(GameId::IW4, destinationMap + "_probe");
        porting::AssetPorter porter(porting::SourceScope(*zone, dependencies, resources.get()), alone.m_context, destinationStock);
        const auto result = porter.Port(asset);
        if (result && asset.m_type == IW3::ASSET_TYPE_MATERIAL)
            destinationSamplers.emplace(asset.m_ptr, porting::iw3_iw4::CustomSamplers(static_cast<const IW4::Material*>((*result)->m_ptr)->techniqueSet));
        return result.has_value();
    };
    std::map<const void*, bool> good;
    const auto isGood = [&](const XAssetInfoGeneric* asset)
    {
        if (!asset)
            return false;
        const auto found = good.find(asset->m_ptr);
        if (found != good.end())
            return found->second;
        return good.emplace(asset->m_ptr, converts(*asset)).first->second;
    };

    const IW3::Material* fallbackMaterial = nullptr;
    std::map<const IW3::Material*, const IW3::Material*> materialSubstitutes;
    for (auto i = 0; i < world.surfaceCount; i++)
    {
        const auto* material = world.dpvs.surfaces[i].material;
        if (materialSubstitutes.contains(material))
            continue;
        const auto ok = isGood(FindFull(scopeZones, IW3::ASSET_TYPE_MATERIAL, material->info.name));
        materialSubstitutes.emplace(material, ok ? material : nullptr);
        if (ok && !fallbackMaterial && material->cameraRegion == IW3::CAMERA_REGION_LIT && material->info.sortKey == 4)
            fallbackMaterial = material;
    }
    REQUIRE(fallbackMaterial);
    auto substitutedMaterials = 0u;
    for (auto& [material, substitute] : materialSubstitutes)
    {
        if (substitute)
            continue;
        auto unlit = false;
        for (auto i = 0; i < world.surfaceCount; i++)
            unlit |= world.dpvs.surfaces[i].material == material
                     && static_cast<unsigned char>(world.dpvs.surfaces[i].lightmapIndex) >= static_cast<unsigned>(world.lightmapCount);
        for (const auto pass : {0, 1, 2})
        {
            for (const auto& [candidate, candidateSubstitute] : materialSubstitutes)
            {
                if (candidateSubstitute == candidate && destinationSamplers.contains(candidate)
                    && !(unlit && (destinationSamplers.at(candidate) & porting::iw3_iw4::CUSTOM_SAMPLER_LIGHTMAPS))
                    && (pass == 2 || candidate->cameraRegion == material->cameraRegion) && (pass >= 1 || candidate->info.sortKey == material->info.sortKey))
                {
                    substitute = candidate;
                    break;
                }
            }
            if (substitute)
                break;
        }
        REQUIRE(substitute);
        substitutedMaterials++;
        std::cout << std::format("INGAME\tmaterial\t{} -> {}\n", material->info.name, substitute->info.name);
    }

    const IW3::XModel* fallbackModel = nullptr;
    std::map<const IW3::XModel*, const IW3::XModel*> modelSubstitutes;
    for (auto i = 0u; i < world.dpvs.smodelCount; i++)
    {
        const auto* model = world.dpvs.smodelDrawInsts[i].model;
        if (modelSubstitutes.contains(model))
            continue;
        const auto ok = isGood(FindFull(scopeZones, IW3::ASSET_TYPE_XMODEL, model->name));
        modelSubstitutes.emplace(model, ok ? model : nullptr);
        if (ok && !fallbackModel)
            fallbackModel = model;
    }
    for (auto i = 0u; i < cm.numStaticModels; i++)
    {
        const auto* model = cm.staticModelList[i].xmodel;
        if (!modelSubstitutes.contains(model))
            modelSubstitutes.emplace(model, isGood(FindFull(scopeZones, IW3::ASSET_TYPE_XMODEL, model->name)) ? model : nullptr);
    }
    REQUIRE(fallbackModel);
    auto substitutedModels = 0u;
    for (auto& [model, substitute] : modelSubstitutes)
    {
        if (!substitute)
        {
            substitute = fallbackModel;
            substitutedModels++;
        }
    }

    auto variant = CreateSourceZone(GameId::IW3, sourceMap + "_ingame");
    auto sharedScripts = CreateSourceZone(GameId::IW3, sourceMap + "_ingame_shared");
    auto& memory = variant->Memory();
    auto* worldCopy = memory.Alloc<IW3::GfxWorld>();
    *worldCopy = world;
    worldCopy->dpvs.surfaces = memory.Alloc<IW3::GfxSurface>(static_cast<std::size_t>(world.surfaceCount));
    for (auto i = 0; i < world.surfaceCount; i++)
    {
        worldCopy->dpvs.surfaces[i] = world.dpvs.surfaces[i];
        worldCopy->dpvs.surfaces[i].material = const_cast<IW3::Material*>(materialSubstitutes.at(world.dpvs.surfaces[i].material));
    }
    worldCopy->materialMemory = memory.Alloc<IW3::MaterialMemory>(static_cast<std::size_t>(world.materialMemoryCount));
    for (auto i = 0; i < world.materialMemoryCount; i++)
    {
        worldCopy->materialMemory[i] = world.materialMemory[i];
        if (const auto found = materialSubstitutes.find(world.materialMemory[i].material); found != materialSubstitutes.end())
            worldCopy->materialMemory[i].material = const_cast<IW3::Material*>(found->second);
    }
    worldCopy->dpvs.smodelDrawInsts = memory.Alloc<IW3::GfxStaticModelDrawInst>(world.dpvs.smodelCount);
    for (auto i = 0u; i < world.dpvs.smodelCount; i++)
    {
        worldCopy->dpvs.smodelDrawInsts[i] = world.dpvs.smodelDrawInsts[i];
        worldCopy->dpvs.smodelDrawInsts[i].model = const_cast<IW3::XModel*>(modelSubstitutes.at(world.dpvs.smodelDrawInsts[i].model));
    }
    variant->m_pools.AddAsset(IW3::ASSET_TYPE_GFXWORLD, sourceBsp, worldCopy, worldAsset->m_dependencies, {}, {});

    auto* clipCopy = memory.Alloc<IW3::clipMap_t>();
    *clipCopy = cm;
    clipCopy->staticModelList = memory.Alloc<IW3::cStaticModel_s>(cm.numStaticModels);
    for (auto i = 0u; i < cm.numStaticModels; i++)
    {
        clipCopy->staticModelList[i] = cm.staticModelList[i];
        clipCopy->staticModelList[i].xmodel = const_cast<IW3::XModel*>(modelSubstitutes.at(cm.staticModelList[i].xmodel));
    }
    if (scriptMode && !realScripts)
    {
        const auto level = std::format(R"(#include maps\mp\_xwscr_util;

main()
{{
	maps\mp\{0}_xw::main();
	maps\mp\_load::main();
	maps\mp\_compass::setupMiniMap( "compass_map_{0}" );
	setExpFog( 800, 6000, 0.5, 0.5, 0.55, 0 );
	visionSetNaked( "{0}", 0 );
	game["allies"] = "marines";
	game["axis"] = "opfor";
	game["attackers"] = "axis";
	game["defenders"] = "allies";
	game["allies_soldiertype"] = "desert";
	game["axis_soldiertype"] = "desert";
	level.xw_model = "{1}";
	precacheModel( level.xw_model );
	setdvar( "xw_scr_main", "1" );
	xw_util();
/#
	println( "xw developer block" );
#/
}}

unused()
{{
	return self getStat( 2301 );
}}
)",
                                       sourceMap,
                                       fallbackModel->name);
        const std::vector<std::pair<std::string, std::string>> scripts{
            {std::format("maps/mp/{}.gsc", sourceMap), level},
            {std::format("maps/mp/{}_xw.gsc", sourceMap), "main()\n{\n\tlevel.xw_fx = 1;\n\tsetdvar( \"xw_scr_fx\", \"1\" );\n}\n"},
            {"maps/mp/_xwscr_util.gsc", "#include maps\\mp\\_xwscr_more;\n\nxw_util()\n{\n\tsetdvar( \"xw_scr_util\", \"1\" );\n\txw_more();\n}\n"},
            {"maps/mp/_xwscr_more.gsc", "xw_more()\n{\n\tsetdvar( \"xw_scr_more\", getdvar( \"mapname\" ) );\n}\n"},
        };
        if (destructibleMode)
        {
            auto& sharedMemory = sharedScripts->Memory();
            auto* file = sharedMemory.Alloc<IW3::RawFile>();
            file->name = sharedMemory.Dup("maps/mp/_destructible_types.gsc");
            file->len = static_cast<int>(std::strlen(INGAME_DESTRUCTIBLE_TYPES));
            file->buffer = INGAME_DESTRUCTIBLE_TYPES;
            sharedScripts->m_pools.AddAsset(IW3::ASSET_TYPE_RAWFILE, file->name, file, {}, {}, {});
        }
        if (globalEffectsMode)
        {
            std::optional<std::string> placing;
            for (const auto* scope : dependencies)
            {
                if (const auto* stockTable = scope->m_pools.GetAsset<IW3::AssetRawFile>("maps/mp/_global_fx.gsc"))
                {
                    const std::string stockText(stockTable->Asset()->buffer, static_cast<std::size_t>(stockTable->Asset()->len));
                    const auto at = stockText.find("\nglobal_FX( targetname");
                    REQUIRE(at != std::string::npos);
                    placing = stockText.substr(at + 1u);
                    break;
                }
            }
            REQUIRE(placing);
            const auto table = std::string(INGAME_GLOBAL_EFFECTS_TABLE) + *placing;
            auto& sharedMemory = sharedScripts->Memory();
            auto* file = sharedMemory.Alloc<IW3::RawFile>();
            file->name = sharedMemory.Dup("maps/mp/_global_fx.gsc");
            file->len = static_cast<int>(table.size());
            file->buffer = sharedMemory.Dup(table.c_str());
            sharedScripts->m_pools.AddAsset(IW3::ASSET_TYPE_RAWFILE, file->name, file, {}, {}, {});
        }
        for (const auto& [name, text] : scripts)
        {
            auto* file = memory.Alloc<IW3::RawFile>();
            file->name = memory.Dup(name.c_str());
            file->len = static_cast<int>(text.size());
            file->buffer = memory.Dup(text.c_str());
            variant->m_pools.AddAsset(IW3::ASSET_TYPE_RAWFILE, name, file, {}, {}, {});
        }
    }
    auto clipDependencies = clipAsset->m_dependencies;
    if (scriptMode)
    {
        auto entities = porting::iw3_iw4::ParseEntityString(
            std::string_view(entityAsset->Asset()->entityString, static_cast<std::size_t>(entityAsset->Asset()->numEntityChars)));
        REQUIRE(entities);
        auto kept = 0u;
        const auto removed = std::erase_if(
            *entities,
            [destructibleMode, &kept](porting::iw3_iw4::MapEntity& entity)
            {
                const auto* targetname = entity.Last("targetname");
                if (!targetname || !(porting::iw3_iw4::SameKey(*targetname, "destructible") || porting::iw3_iw4::SameKey(*targetname, "delete_on_load")))
                    return false;
                const auto* type = entity.Last("destructible_type");
                if (!destructibleMode || !type)
                    return true;
                for (const auto color : {"silv", "red"})
                {
                    if (*type != std::format("vehicle_80s_sedan1_{}", color))
                        continue;
                    for (auto& [key, value] : entity.m_properties)
                    {
                        if (key == "destructible_type")
                            value = std::format("xw_sedan_{}", color);
                    }
                    kept++;
                    return false;
                }
                return true;
            });
        std::cout << std::format("INGAME\tscripts\tkept {} destructible entities under original types\n", kept);
        if (globalEffectsMode)
        {
            const auto spawn = std::ranges::find_if(*entities,
                                                    [](const porting::iw3_iw4::MapEntity& entity)
                                                    {
                                                        return entity.Classname() == "mp_dm_spawn" && entity.Last("origin");
                                                    });
            REQUIRE(spawn != entities->end());
            float x = 0.0f, y = 0.0f, z = 0.0f;
            REQUIRE(std::sscanf(spawn->Last("origin")->c_str(), "%f %f %f", &x, &y, &z) == 3);
            const std::vector<std::tuple<std::string, float, float, float, std::optional<std::string>>> structs{
                {"xw_barrel_origin",     96.0f,  0.0f,   0.0f,  "270 0 0"},
                {"xw_barrel_origin",     96.0f,  96.0f,  0.0f,  "270 0 0"},
                {"xw_glow_origin",       0.0f,   96.0f,  48.0f, "0 0 0"  },
                {"xw_fluor_origin",      -96.0f, 0.0f,   64.0f, std::nullopt},
                {"barrel_fireFX_origin", 0.0f,   -96.0f, 0.0f,  "270 0 0"},
            };
            for (const auto& [targetname, dx, dy, dz, angles] : structs)
            {
                porting::iw3_iw4::MapEntity entity;
                const auto origin = std::format("{} {} {}", x + dx, y + dy, z + dz);
                entity.m_properties.push_back({"classname", "script_struct"});
                entity.m_properties.push_back({"origin", origin});
                if (angles)
                    entity.m_properties.push_back({"angles", *angles});
                entity.m_properties.push_back({"targetname", targetname});
                entities->emplace_back(std::move(entity));
                std::cout << std::format("INGAME\tglobalfx\t{}\t{}\t{}\n", targetname, origin, angles.value_or("-"));
            }
        }
        const auto text = porting::iw3_iw4::SerializeEntities(*entities);
        REQUIRE(text);
        auto* entsCopy = memory.Alloc<IW3::MapEnts>();
        entsCopy->name = memory.Dup(sourceBsp.c_str());
        entsCopy->entityString = memory.Dup(text->c_str());
        entsCopy->numEntityChars = static_cast<int>(text->size() + 1u);
        auto* entsInfo = variant->m_pools.AddAsset(IW3::ASSET_TYPE_MAP_ENTS, sourceBsp, entsCopy, entityAsset->m_dependencies, {}, {});
        clipCopy->mapEnts = entsCopy;
        std::ranges::replace(clipDependencies, static_cast<XAssetInfoGeneric*>(const_cast<XAssetInfo<IW3::MapEnts>*>(entityAsset)), entsInfo);
        std::cout << std::format("INGAME\tscripts\tremoved {} destructible entities\n", removed);
    }
    variant->m_pools.AddAsset(IW3::ASSET_TYPE_CLIPMAP_PVS, sourceBsp, clipCopy, clipDependencies, {}, {});

    Destination destination(GameId::IW4, destinationMap, true);
    auto& destinationMemory = destination.m_zone->Memory();

    {
        std::vector<const Zone*> variantScope{sharedScripts.get(), zone.get()};
        variantScope.insert(variantScope.end(), dependencies.begin(), dependencies.end());
        porting::AssetPorter porter(porting::SourceScope(*variant, variantScope, resources.get()), destination.m_context, destinationStock);
        REQUIRE(!porter.RenameMap(sourceMap, destinationMap));
        for (const auto type : {IW3::ASSET_TYPE_CLIPMAP_PVS, IW3::ASSET_TYPE_COMWORLD, IW3::ASSET_TYPE_GAMEWORLD_MP, IW3::ASSET_TYPE_GFXWORLD})
        {
            const auto result = porter.Port(type, sourceBsp);
            INFO((result ? std::string() : result.error()));
            REQUIRE(result);
        }
        if (scriptMode)
        {
            const auto result = porter.Port<IW3::AssetRawFile>(std::format("maps/mp/{}.gsc", sourceMap));
            INFO((result ? std::string() : result.error()));
            REQUIRE(result);
        }
        porter.Complete();
        for (const auto& requirement : porter.RuntimeRequirements())
            std::cout << std::format("INGAME\trequirement\t{}\t{}\n", porting::RuntimeCapabilityName(requirement.m_capability), requirement.m_asset_name);
    }

    auto* clipMapAsset = destination.m_zone->m_pools.GetAsset<IW4::AssetClipMapMp>(destinationBsp);
    REQUIRE(clipMapAsset);
    const auto* convertedEnts = destination.m_zone->m_pools.GetAsset<IW4::AssetMapEnts>(destinationBsp);
    REQUIRE(convertedEnts);
    REQUIRE(clipMapAsset->Asset()->mapEnts == convertedEnts->Asset());
    const auto sourceEntities = porting::iw3_iw4::ParseEntityString(
        std::string_view(entityAsset->Asset()->entityString, static_cast<std::size_t>(entityAsset->Asset()->numEntityChars)));
    const auto convertedEntities = porting::iw3_iw4::ParseEntityString(
        std::string_view(convertedEnts->Asset()->entityString, static_cast<std::size_t>(convertedEnts->Asset()->numEntityChars)));
    REQUIRE(sourceEntities);
    REQUIRE(convertedEntities);
    if (scriptMode)
    {
        for (const auto* asset : destination.m_zone->m_pools.PoolAssets<IW4::AssetRawFile>())
        {
            std::cout << std::format("INGAME\tscript\t{}\n", asset->m_name);
            const auto text = porting::iw3_iw4::Iw4RawFileText(*asset->Asset());
            REQUIRE(text);
            const auto path = fs::path(userMapRoot) / (destinationMap + "_scripts") / asset->m_name;
            fs::create_directories(path.parent_path());
            std::ofstream copy(path, std::ios::binary);
            copy << *text;
        }
        if (const auto* record = std::getenv("OAT_INGAME_SCRIPT_RECORD"))
        {
            auto* file = destination.m_zone->m_pools.GetAsset<IW4::AssetRawFile>(porting::iw3_iw4::ScriptCompatibilityRecordName(destinationMap));
            REQUIRE(file);
            std::string text(record);
            for (auto at = text.find("\\n"); at != std::string::npos; at = text.find("\\n"))
                text.replace(at, 2u, "\n");
            file->Asset()->len = static_cast<int>(text.size());
            file->Asset()->data.buffer = destinationMemory.Dup(text.c_str());
            std::cout << std::format("INGAME\trecord\t{}\n", text);
        }
    }
    else
    {
        const auto script = MapEntsDriverScript(cm, *sourceEntities, *convertedEntities, sourceMap);
        auto* scriptFile = destinationMemory.Alloc<IW4::RawFile>();
        const auto scriptName = std::format("maps/mp/{}.gsc", destinationMap);
        scriptFile->name = destinationMemory.Dup(scriptName.c_str());
        scriptFile->len = static_cast<int>(script.size());
        scriptFile->data.buffer = destinationMemory.Dup(script.c_str());
        destination.m_zone->m_pools.AddAsset(IW4::ASSET_TYPE_RAWFILE, scriptName, scriptFile, {}, {}, {});
        std::ofstream copy(fs::path(userMapRoot) / (destinationMap + "_driver.gsc"));
        copy << script;
    }
    const auto* convertedWorld = destination.m_zone->m_pools.GetAsset<IW4::AssetGfxWorld>(destinationBsp);
    REQUIRE(convertedWorld);

    const auto loaded = WriteAndLoad(destination);
    REQUIRE(loaded->m_pools.GetAsset<IW4::AssetGfxWorld>(destinationBsp));
    REQUIRE(loaded->m_pools.GetAsset<IW4::AssetClipMapMp>(destinationBsp)->Asset()->mapEnts
            == loaded->m_pools.GetAsset<IW4::AssetMapEnts>(destinationBsp)->Asset());

    const auto target = fs::path(userMapRoot) / destinationMap;
    fs::create_directories(target);
    fs::copy_file(
        oat::paths::GetTempDirectory("ObjPortingTests") / (destinationMap + ".ff"), target / (destinationMap + ".ff"), fs::copy_options::overwrite_existing);
    if (const auto* iwd = destination.m_out.GetMockedFile(destinationMap + ".iwd"))
    {
        std::ofstream stream(target / (destinationMap + ".iwd"), std::ios::binary);
        stream.write(reinterpret_cast<const char*>(iwd->m_data.data()), static_cast<std::streamsize>(iwd->m_data.size()));
    }
    if (scriptMode)
    {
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
        std::cout << std::format("INGAME\tarena\t{}\t{}\n", allies[1].str(), axis[1].str());
    }
    for (auto i = 0; i < world.surfaceCount; i++)
    {
        const auto& surface = world.dpvs.surfaces[i];
        if (porting::iw3_iw4::IsWaterMaterial(*surface.material))
        {
            std::cout << std::format("INGAME\twater\t{} {} {} .. {} {} {} probe {}\n",
                                     surface.bounds[0][0],
                                     surface.bounds[0][1],
                                     surface.bounds[0][2],
                                     surface.bounds[1][0],
                                     surface.bounds[1][1],
                                     surface.bounds[1][2],
                                     static_cast<int>(surface.reflectionProbeIndex));
            break;
        }
    }
    for (auto i = 0u; i < world.dpvs.smodelCount; i += std::max(1u, world.dpvs.smodelCount / 6u))
    {
        const auto& draw = world.dpvs.smodelDrawInsts[i];
        std::cout << std::format(
            "INGAME\tsmodel\t{} {} {} {} {}\n", i, draw.model->name, draw.placement.origin[0], draw.placement.origin[1], draw.placement.origin[2]);
    }
    const auto& loadedClipMap = *loaded->m_pools.GetAsset<IW4::AssetClipMapMp>(destinationBsp)->Asset();
    REQUIRE(loaded->m_pools.GetAsset<IW4::AssetFxWorld>(destinationBsp));
    CHECK(loadedClipMap.dynEntCount[0] == cm.dynEntCount[0]);
    CHECK(loadedClipMap.dynEntCount[1] == cm.dynEntCount[1]);
    std::cout << std::format(
        "INGAME\tsummary\tmaterials substituted={} models substituted={} entities={} dynEnts={},{} surfaces={} smodels={} probes={} iwd={}\n",
        substitutedMaterials,
        substitutedModels,
        convertedEntities->size(),
        loadedClipMap.dynEntCount[0],
        loadedClipMap.dynEntCount[1],
        convertedWorld->Asset()->surfaceCount,
        convertedWorld->Asset()->dpvs.smodelCount,
        convertedWorld->Asset()->draw.reflectionProbeCount,
        destination.m_out.GetMockedFile(destinationMap + ".iwd") ? "yes" : "no");
}
