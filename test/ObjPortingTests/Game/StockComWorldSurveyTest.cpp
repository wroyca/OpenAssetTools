#include "Game/IW3/IW3.h"
#include "Game/IW4/IW4.h"
#include "Porting/AssetPorter.h"
#include "PortingTestUtils.h"
#include "StockTestUtils.h"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <format>
#include <iostream>
#include <limits>
#include <map>
#include <set>
#include <string>
#include <vector>

using namespace stock_test;

namespace
{
    struct FloatRange
    {
        double m_min = std::numeric_limits<double>::infinity();
        double m_max = -std::numeric_limits<double>::infinity();

        void Add(const double value)
        {
            m_min = std::min(m_min, value);
            m_max = std::max(m_max, value);
        }

        [[nodiscard]] std::string Text() const
        {
            if (m_min > m_max)
                return "-";
            return std::format("{:.6g}..{:.6g}", m_min, m_max);
        }
    };

    void Line(const std::string& game, const std::string& map, const std::string& key, const std::string& value)
    {
        std::cout << std::format("LIGHTSTAT\t{}\t{}\t{}\t{}\n", game, map, key, value);
    }

    std::vector<std::string> MapNames(const fs::path& directory)
    {
        std::vector<std::string> maps;
        for (const auto& entry : fs::directory_iterator(directory))
        {
            const auto stem = entry.path().stem().string();
            if (entry.path().extension() == ".ff" && stem.starts_with("mp_") && !stem.ends_with("_load"))
                maps.emplace_back(stem);
        }
        std::ranges::sort(maps);
        return maps;
    }

    std::vector<std::map<std::string, std::string>> Entities(const char* text, const int length)
    {
        std::vector<std::map<std::string, std::string>> entities;
        const std::string source(text, static_cast<std::size_t>(std::max(length, 0)));
        std::vector<std::string> tokens;
        for (std::size_t i = 0; i < source.size();)
        {
            if (source[i] == '"')
            {
                const auto end = source.find('"', i + 1u);
                if (end == std::string::npos)
                    break;
                tokens.emplace_back(source.substr(i + 1u, end - i - 1u));
                i = end + 1u;
            }
            else if (source[i] == '{' || source[i] == '}')
                tokens.emplace_back(1u, source[i++]);
            else
                i++;
        }

        std::map<std::string, std::string> entity;
        for (std::size_t i = 0; i < tokens.size(); i++)
        {
            if (tokens[i] == "{")
                entity.clear();
            else if (tokens[i] == "}")
                entities.emplace_back(entity);
            else if (i + 1u < tokens.size())
            {
                entity[tokens[i]] = tokens[i + 1u];
                i++;
            }
        }

        return entities;
    }

    template<typename GfxWorld_t, typename ClipMap_t, typename SurfaceLight_t>
    void SurveyWorldLighting(const std::string& game,
                             const std::string& map,
                             const unsigned comLightCount,
                             const unsigned sunIndex,
                             const GfxWorld_t& gfx,
                             const ClipMap_t* clip,
                             const SurfaceLight_t& surfaceLight)
    {
        std::set<int> surfaceIndices, smodelIndices, gridIndices;
        for (auto i = 0u; i < static_cast<unsigned>(gfx.surfaceCount); i++)
            surfaceIndices.emplace(static_cast<unsigned char>(surfaceLight(gfx.dpvs.surfaces[i])));
        for (auto i = 0u; i < gfx.dpvs.smodelCount; i++)
            smodelIndices.emplace(static_cast<unsigned char>(gfx.dpvs.smodelDrawInsts[i].primaryLightIndex));
        for (auto i = 0u; i < gfx.lightGrid.entryCount; i++)
            gridIndices.emplace(static_cast<unsigned char>(gfx.lightGrid.entries[i].primaryLightIndex));
        const auto text = [](const std::set<int>& values)
        {
            if (values.empty())
                return std::string("-");
            return std::format("{}..{} distinct={}", *values.begin(), *values.rbegin(), values.size());
        };
        auto shadowSurfaces = 0u, shadowModels = 0u;
        if (gfx.shadowGeom)
        {
            for (auto i = 0u; i < gfx.primaryLightCount; i++)
            {
                shadowSurfaces += gfx.shadowGeom[i].surfaceCount;
                shadowModels += gfx.shadowGeom[i].smodelCount;
            }
        }
        Line(game,
             map,
             "gfxlights",
             std::format("gfxCount={} comCount={} sun={} surfaces=({}) smodels=({}) grid=({}) entityShadowVis={} shadowGeom={} shadowSurfaces={} "
                         "shadowModels={} lightRegion={}",
                         gfx.primaryLightCount,
                         comLightCount,
                         sunIndex,
                         text(surfaceIndices),
                         text(smodelIndices),
                         text(gridIndices),
                         gfx.primaryLightEntityShadowVis ? "set" : "null",
                         gfx.shadowGeom ? "set" : "null",
                         shadowSurfaces,
                         shadowModels,
                         gfx.lightRegion ? "set" : "null"));

        if (!clip)
            return;
        auto sameIndex = 0u;
        std::multiset<std::string> clipKeys, gfxKeys;
        const auto key = [](const char* name, const float* origin)
        {
            return std::format("{} {:.2f} {:.2f} {:.2f}", name[0] == ',' ? name + 1 : name, origin[0], origin[1], origin[2]);
        };
        for (auto i = 0u; i < clip->numStaticModels; i++)
            clipKeys.emplace(key(clip->staticModelList[i].xmodel->name, clip->staticModelList[i].origin));
        for (auto i = 0u; i < gfx.dpvs.smodelCount; i++)
        {
            const auto& draw = gfx.dpvs.smodelDrawInsts[i];
            gfxKeys.emplace(key(draw.model->name, draw.placement.origin));
            if (i < clip->numStaticModels
                && key(draw.model->name, draw.placement.origin) == key(clip->staticModelList[i].xmodel->name, clip->staticModelList[i].origin))
                sameIndex++;
        }
        auto clipInGfx = 0u;
        for (const auto& value : clipKeys)
            clipInGfx += gfxKeys.contains(value) ? 1u : 0u;
        Line(game,
             map,
             "smodellink",
             std::format("clip={} gfx={} sameIndex={} clipPlacedInGfx={}", clip->numStaticModels, gfx.dpvs.smodelCount, sameIndex, clipInGfx));
    }

    template<typename ComWorld_t, typename LightDefAsset_t, typename MapEntsAsset_t>
    void SurveyLights(const std::string& game, const std::string& map, const Zone& zone, const std::vector<const Zone*>& common, const ComWorld_t& world)
    {
        Line(game, map, "count", std::format("{}", world.primaryLightCount));
        std::map<int, unsigned> types;
        std::map<int, FloatRange> radius, cosOuter, cosInner, cosExpanded, rotation, translation, colorMax, dirLength;
        std::map<int, std::set<int>> exponents, shadow, unused;
        std::map<int, unsigned> expandedBelowOuter, innerBelowOuter, withDef;
        std::set<std::string> defs;
        std::string order;
        for (auto i = 0u; i < world.primaryLightCount; i++)
        {
            const auto& light = world.primaryLights[i];
            const int type = static_cast<unsigned char>(light.type);
            types[type]++;
            order += std::format("{}", type);
            radius[type].Add(light.radius);
            cosOuter[type].Add(light.cosHalfFovOuter);
            cosInner[type].Add(light.cosHalfFovInner);
            cosExpanded[type].Add(light.cosHalfFovExpanded);
            rotation[type].Add(light.rotationLimit);
            translation[type].Add(light.translationLimit);
            colorMax[type].Add(std::max({light.color[0], light.color[1], light.color[2]}));
            dirLength[type].Add(std::sqrt(light.dir[0] * light.dir[0] + light.dir[1] * light.dir[1] + light.dir[2] * light.dir[2]));
            exponents[type].emplace(static_cast<unsigned char>(light.exponent));
            shadow[type].emplace(static_cast<unsigned char>(light.canUseShadowMap));
            unused[type].emplace(static_cast<unsigned char>(light.unused));
            expandedBelowOuter[type] += light.cosHalfFovExpanded < light.cosHalfFovOuter ? 1u : 0u;
            innerBelowOuter[type] += light.cosHalfFovInner < light.cosHalfFovOuter ? 1u : 0u;
            if (light.defName)
            {
                withDef[type]++;
                defs.emplace(light.defName);
            }
        }
        Line(game, map, "order", order.size() > 64 ? order.substr(0, 64) + "..." : order);
        for (const auto& [type, count] : types)
        {
            std::string exponentText, shadowText, unusedText;
            for (const auto value : exponents[type])
                exponentText += std::format("{} ", value);
            for (const auto value : shadow[type])
                shadowText += std::format("{} ", value);
            for (const auto value : unused[type])
                unusedText += std::format("{} ", value);
            Line(game,
                 map,
                 std::format("type{}", type),
                 std::format("count={} withDef={} shadow=({}) exponent=({}) unused=({}) color={} dir={} radius={} cosOuter={} cosInner={} cosExpanded={} "
                             "expandedBelowOuter={} innerBelowOuter={} rotation={} translation={}",
                             count,
                             withDef[type],
                             shadowText,
                             exponentText,
                             unusedText,
                             colorMax[type].Text(),
                             dirLength[type].Text(),
                             radius[type].Text(),
                             cosOuter[type].Text(),
                             cosInner[type].Text(),
                             cosExpanded[type].Text(),
                             expandedBelowOuter[type],
                             innerBelowOuter[type],
                             rotation[type].Text(),
                             translation[type].Text()));
        }

        for (const auto& def : defs)
        {
            std::string where;
            const auto* own = zone.m_pools.GetAsset<LightDefAsset_t>(def);
            if (own)
            {
                where = own->IsReference() ? "map(ref)"
                                           : std::format("map lmap={} image={}",
                                                         own->Asset()->lmapLookupStart,
                                                         own->Asset()->attenuation.image ? own->Asset()->attenuation.image->name : "-");
            }
            for (const auto* other : common)
            {
                if (const auto* asset = other->m_pools.GetAsset<LightDefAsset_t>(def); asset && !asset->IsReference())
                    where += std::format(" {} lmap={}", other->m_name, asset->Asset()->lmapLookupStart);
            }
            Line(game, map, "def", std::format("{}\t{}", def, where.empty() ? "nowhere" : where));
        }

        for (const auto* asset : zone.m_pools.PoolAssets<MapEntsAsset_t>())
        {
            if (asset->IsReference())
                continue;
            auto lights = 0u, withIndex = 0u, outside = 0u;
            std::set<std::string> classes;
            std::set<int> referencedTypes;
            for (const auto& entity : Entities(asset->Asset()->entityString, asset->Asset()->numEntityChars))
            {
                const auto classname = entity.contains("classname") ? entity.at("classname") : "";
                if (!classname.starts_with("light"))
                    continue;
                lights++;
                classes.emplace(classname);
                if (!entity.contains("pl#"))
                    continue;
                withIndex++;
                const auto index = std::stoul(entity.at("pl#"));
                if (index >= world.primaryLightCount)
                    outside++;
                else
                    referencedTypes.emplace(static_cast<unsigned char>(world.primaryLights[index].type));
            }
            std::string classText, typeText;
            for (const auto& value : classes)
                classText += value + " ";
            for (const auto value : referencedTypes)
                typeText += std::format("{} ", value);
            Line(game,
                 map,
                 "entities",
                 std::format("lightEntities={} withIndex={} outside={} classes=({}) referencedTypes=({})", lights, withIndex, outside, classText, typeText));
        }
    }
} // namespace

TEST_CASE("Stock primary lights and game worlds", "[.stock][survey][world][comworld]")
{
    const auto* root3 = std::getenv("OAT_IW3_PATH");
    const auto* root4 = std::getenv("OAT_IW4_PATH");
    if (!root3 || !root4)
        SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

    const auto directory4 = fs::path(root4) / "zone" / "english";
    std::vector<std::unique_ptr<Zone>> common4;
    std::vector<const Zone*> commonPointers4;
    for (const auto* name : {"code_post_gfx", "code_post_gfx_mp", "common_mp", "localized_common_mp", "localized_code_post_gfx_mp"})
        commonPointers4.emplace_back(common4.emplace_back(LoadStockZone(directory4, name)).get());
    const auto brecourt4 = LoadStockZone(directory4, "mp_brecourt");

    const auto directory3 = fs::path(root3) / "zone" / "english";
    std::vector<std::unique_ptr<Zone>> common3;
    std::vector<const Zone*> commonPointers3;
    for (const auto* name : {"code_post_gfx_mp", "common_mp"})
        commonPointers3.emplace_back(common3.emplace_back(LoadStockZone(directory3, name)).get());
    for (const auto& map : MapNames(directory3))
    {
        const auto zone = LoadStockZone(directory3, map);
        for (const auto* asset : zone->m_pools.PoolAssets<IW3::AssetComWorld>())
        {
            if (!asset->IsReference())
                SurveyLights<IW3::ComWorld, IW3::AssetLightDef, IW3::AssetMapEnts>("iw3", map, *zone, commonPointers3, *asset->Asset());
        }
        {
            const IW3::ComWorld* com = nullptr;
            const IW3::GfxWorld* gfx = nullptr;
            const IW3::clipMap_t* clip = nullptr;
            for (const auto* asset : zone->m_pools.PoolAssets<IW3::AssetComWorld>())
                com = asset->IsReference() ? com : asset->Asset();
            for (const auto* asset : zone->m_pools.PoolAssets<IW3::AssetGfxWorld>())
                gfx = asset->IsReference() ? gfx : asset->Asset();
            for (const auto* asset : zone->m_pools.PoolAssets<IW3::AssetClipMapPvs>())
                clip = asset->IsReference() ? clip : asset->Asset();
            if (com && gfx)
            {
                SurveyWorldLighting("iw3",
                                    map,
                                    com->primaryLightCount,
                                    gfx->sunPrimaryLightIndex,
                                    *gfx,
                                    clip,
                                    [](const IW3::GfxSurface& surface)
                                    {
                                        return surface.primaryLightIndex;
                                    });
            }
        }
        for (const auto* asset : zone->m_pools.PoolAssets<IW3::AssetLightDef>())
            Line("iw3", map, "zoneLightDef", std::format("{}{}", asset->IsReference() ? "ref:" : "", asset->m_name));

        std::set<std::string> staticModels, dynamicModels, entityModels;
        for (const auto* asset : zone->m_pools.PoolAssets<IW3::AssetClipMapPvs>())
        {
            if (asset->IsReference())
                continue;
            const auto& cm = *asset->Asset();
            const auto strip = [](const char* name)
            {
                return std::string(name[0] == ',' ? name + 1 : name);
            };
            for (auto i = 0u; i < cm.numStaticModels; i++)
                staticModels.emplace(strip(cm.staticModelList[i].xmodel->name));
            for (auto i = 0u; i < cm.dynEntCount[0]; i++)
            {
                if (cm.dynEntDefList[0][i].xModel)
                    dynamicModels.emplace(strip(cm.dynEntDefList[0][i].xModel->name));
            }
        }
        for (const auto* asset : zone->m_pools.PoolAssets<IW3::AssetMapEnts>())
        {
            if (asset->IsReference())
                continue;
            for (const auto& entity : Entities(asset->Asset()->entityString, asset->Asset()->numEntityChars))
            {
                if (entity.contains("model") && !entity.at("model").starts_with('*'))
                    entityModels.emplace(entity.at("model"));
            }
        }
        std::string scripts;
        for (const auto* asset : zone->m_pools.PoolAssets<IW3::AssetRawFile>())
        {
            if (!asset->IsReference() && asset->Asset()->buffer)
                scripts += std::string(asset->Asset()->buffer, static_cast<std::size_t>(std::max(asset->Asset()->len, 0))) + "\n";
        }
        auto withMapZone = 0u, withMapZoneInEntities = 0u, dynamicWithMapZone = 0u;
        for (const auto& name : dynamicModels)
            dynamicWithMapZone += brecourt4->m_pools.GetAsset<IW4::AssetXModel>(name) ? 1u : 0u;
        auto conflicting = 0u, conflictingInEntities = 0u, conflictingInScripts = 0u, conflictingDynamic = 0u, inEntities = 0u, inScripts = 0u;
        std::string examples;
        for (const auto& name : staticModels)
        {
            const auto entity = entityModels.contains(name);
            const auto script = scripts.find('"' + name + '"') != std::string::npos;
            inEntities += entity ? 1u : 0u;
            inScripts += script ? 1u : 0u;
            if (brecourt4->m_pools.GetAsset<IW4::AssetXModel>(name))
            {
                withMapZone++;
                withMapZoneInEntities += entity || script ? 1u : 0u;
            }
            auto conflict = false;
            for (const auto* stockZone : commonPointers4)
                conflict = conflict || stockZone->m_pools.GetAsset<IW4::AssetXModel>(name) != nullptr;
            if (!conflict)
                continue;
            conflicting++;
            conflictingInEntities += entity ? 1u : 0u;
            conflictingInScripts += script ? 1u : 0u;
            conflictingDynamic += dynamicModels.contains(name) ? 1u : 0u;
            if (entity || script)
                examples += name + " ";
        }
        Line("iw3",
             map,
             "modelrefs",
             std::format(
                 "static={} inEntities={} inScripts={} conflictingWithIw4Common={} ofWhichInEntities={} ofWhichInScripts={} ofWhichDynamic={} entityModels={} "
                 "examples=({}) withMpBrecourt={} ofWhichNamed={} dynamicWithMpBrecourt={}",
                 staticModels.size(),
                 inEntities,
                 inScripts,
                 conflicting,
                 conflictingInEntities,
                 conflictingInScripts,
                 conflictingDynamic,
                 entityModels.size(),
                 examples,
                 withMapZone,
                 withMapZoneInEntities,
                 dynamicWithMapZone));
    }

    for (const auto* zone : commonPointers4)
    {
        for (const auto* asset : zone->m_pools.PoolAssets<IW4::AssetLightDef>())
            Line("iw4",
                 zone->m_name,
                 "namespaceLightDef",
                 std::format("{}{} lmap={}", asset->IsReference() ? "ref:" : "", asset->m_name, asset->IsReference() ? 0 : asset->Asset()->lmapLookupStart));
    }
    for (const auto& map : MapNames(directory4))
    {
        const auto zone = LoadStockZone(directory4, map);
        for (const auto* asset : zone->m_pools.PoolAssets<IW4::AssetComWorld>())
        {
            if (!asset->IsReference())
                SurveyLights<IW4::ComWorld, IW4::AssetLightDef, IW4::AssetMapEnts>("iw4", map, *zone, commonPointers4, *asset->Asset());
        }
        {
            const IW4::ComWorld* com = nullptr;
            const IW4::GfxWorld* gfx = nullptr;
            const IW4::clipMap_t* clip = nullptr;
            for (const auto* asset : zone->m_pools.PoolAssets<IW4::AssetComWorld>())
                com = asset->IsReference() ? com : asset->Asset();
            for (const auto* asset : zone->m_pools.PoolAssets<IW4::AssetGfxWorld>())
                gfx = asset->IsReference() ? gfx : asset->Asset();
            for (const auto* asset : zone->m_pools.PoolAssets<IW4::AssetClipMapMp>())
                clip = asset->IsReference() ? clip : asset->Asset();
            if (com && gfx)
            {
                SurveyWorldLighting("iw4",
                                    map,
                                    com->primaryLightCount,
                                    gfx->lastSunPrimaryLightIndex,
                                    *gfx,
                                    clip,
                                    [](const IW4::GfxSurface& surface)
                                    {
                                        return surface.laf.fields.primaryLightIndex;
                                    });
            }
        }
        for (const auto* asset : zone->m_pools.PoolAssets<IW4::AssetGameWorldMp>())
        {
            if (asset->IsReference())
                continue;
            const auto* glass = asset->Asset()->g_glassData;
            if (!glass)
            {
                Line("iw4", map, "glass", "null");
                continue;
            }
            auto padNonZero = 0u;
            for (const auto byte : glass->pad)
                padNonZero += byte ? 1u : 0u;
            Line("iw4",
                 map,
                 "glass",
                 std::format("pieces={} piecesPointer={} damageToWeaken={} damageToDestroy={} names={} namesPointer={} padNonZero={}",
                             glass->pieceCount,
                             glass->glassPieces ? "set" : "null",
                             glass->damageToWeaken,
                             glass->damageToDestroy,
                             glass->glassNameCount,
                             glass->glassNames ? "set" : "null",
                             padNonZero));
        }
        for (const auto* asset : zone->m_pools.PoolAssets<IW4::AssetFxWorld>())
        {
            if (asset->IsReference())
                continue;
            const auto& sys = asset->Asset()->glassSys;
            Line("iw4",
                 map,
                 "fxglass",
                 std::format("defs={} pieceLimit={} initPieces={} cells={} active={}",
                             sys.defCount,
                             sys.pieceLimit,
                             sys.initPieceCount,
                             sys.cellCount,
                             sys.activePieceCount));
        }
        for (const auto* asset : zone->m_pools.PoolAssets<IW4::AssetLightDef>())
            Line("iw4", map, "zoneLightDef", std::format("{}{}", asset->IsReference() ? "ref:" : "", asset->m_name));
    }
}

TEST_CASE("IW3 stock primary lights and game worlds convert to IW4", "[.stock][survey][world][comworld][zoneshard]")
{
    const auto* root3 = std::getenv("OAT_IW3_PATH");
    const auto* root4 = std::getenv("OAT_IW4_PATH");
    if (!root3 || !root4)
        SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");
    const auto directory3 = fs::path(root3) / "zone" / "english";
    const auto directory4 = fs::path(root4) / "zone" / "english";

    auto shard = 0u, shardCount = 1u;
    if (const auto* value = std::getenv("OAT_SURVEY_SHARD"))
        REQUIRE(std::sscanf(value, "%u/%u", &shard, &shardCount) == 2);

    const auto resources = LoadResources(fs::path(root3) / "main");
    const auto destinationResources = LoadResources(fs::path(root4) / "main");
    std::vector<std::unique_ptr<Zone>> stock;
    std::vector<const Zone*> stockZones;
    for (const auto* name : {"code_post_gfx", "code_post_gfx_mp", "common_mp", "localized_common_mp", "localized_code_post_gfx_mp"})
        stockZones.emplace_back(stock.emplace_back(LoadStockZone(directory4, name)).get());
    const porting::DestinationStock destinationStock(stockZones, destinationResources.get());

    struct LightSnapshot
    {
        IW3::ComPrimaryLight m_light;
        std::string m_def_name;
        int m_lmap_lookup_start = 0;
        int m_image_width = 0;
    };

    auto index = 0u;
    for (const auto& map : MapNames(directory3))
    {
        if (index++ % shardCount != shard)
            continue;

        const auto bsp = std::format("maps/mp/{}.d3dbsp", map);
        const auto renamed = map + "_iw3";
        const auto renamedBsp = std::format("maps/mp/{}.d3dbsp", renamed);
        std::vector<LightSnapshot> snapshot;
        porting_test::Destination destination(GameId::IW4, renamed);
        {
            std::vector<std::unique_ptr<Zone>> dependencyZones;
            std::vector<const Zone*> dependencies;
            for (const auto& name : DependencyZones(map))
                dependencies.emplace_back(dependencyZones.emplace_back(LoadStockZone(directory3, name)).get());
            const auto zone = LoadStockZone(directory3, map);
            const porting::SourceScope scope(*zone, dependencies, resources.get());

            const auto* comWorld = zone->m_pools.GetAsset<IW3::AssetComWorld>(bsp);
            REQUIRE(comWorld);
            for (auto i = 0u; i < comWorld->Asset()->primaryLightCount; i++)
            {
                LightSnapshot light{.m_light = comWorld->Asset()->primaryLights[i]};
                if (light.m_light.defName)
                {
                    light.m_def_name = light.m_light.defName;
                    const auto* def = scope.Resolve(IW3::ASSET_TYPE_LIGHT_DEF, light.m_def_name);
                    REQUIRE(def);
                    const auto* asset = static_cast<const IW3::GfxLightDef*>(def->m_ptr);
                    light.m_lmap_lookup_start = asset->lmapLookupStart;
                    if (asset->attenuation.image)
                    {
                        const auto* image = scope.Resolve(IW3::ASSET_TYPE_IMAGE, asset->attenuation.image->name);
                        REQUIRE(image);
                        light.m_image_width = static_cast<const IW3::GfxImage*>(image->m_ptr)->width;
                    }
                }
                light.m_light.defName = nullptr;
                snapshot.emplace_back(light);
            }

            porting::AssetPorter porter(scope, destination.m_context, destinationStock);
            REQUIRE(!porter.RenameMap(map, renamed));
            const auto lights = porter.Port<IW3::AssetComWorld>(bsp);
            Line("convert", map, "comworld", lights ? "converted" : lights.error());
            const auto game = porter.Port<IW3::AssetGameWorldMp>(bsp);
            Line("convert", map, "gameworld", game ? "converted" : game.error());
            if (!lights || !game)
                continue;
            CHECK((*lights)->m_name == renamedBsp);
            CHECK((*game)->m_name == renamedBsp);
            porter.Complete();
        }

        const auto loaded = porting_test::WriteAndLoad(destination);
        const auto* comWorld = loaded->m_pools.GetAsset<IW4::AssetComWorld>(renamedBsp);
        const auto* gameWorld = loaded->m_pools.GetAsset<IW4::AssetGameWorldMp>(renamedBsp);
        REQUIRE(comWorld);
        REQUIRE(gameWorld);
        CHECK(!loaded->m_pools.GetAsset<IW4::AssetComWorld>(bsp));
        CHECK(std::string(comWorld->Asset()->name) == renamedBsp);
        CHECK(std::string(gameWorld->Asset()->name) == renamedBsp);
        REQUIRE(gameWorld->Asset()->g_glassData);
        const auto& glass = *gameWorld->Asset()->g_glassData;
        CHECK(glass.pieceCount == 0u);
        CHECK(glass.glassNameCount == 0u);

        const auto& world = *comWorld->Asset();
        REQUIRE(world.primaryLightCount == snapshot.size());
        auto fieldMismatches = 0u, definitionMismatches = 0u;
        std::set<std::string> definitions;
        for (auto i = 0u; i < world.primaryLightCount; i++)
        {
            const auto& expected = snapshot[i];
            auto actual = world.primaryLights[i];
            const auto* defName = actual.defName;
            actual.defName = nullptr;
            static_assert(sizeof(actual) == sizeof(expected.m_light));
            if (std::memcmp(&actual, &expected.m_light, sizeof(actual)) != 0)
                fieldMismatches++;
            if (expected.m_def_name.empty() != (defName == nullptr))
            {
                definitionMismatches++;
                continue;
            }
            if (!defName)
                continue;
            definitions.emplace(defName);
            const auto* def = loaded->m_pools.GetAsset<IW4::AssetLightDef>(defName);
            if (!def || !def->Asset()->attenuation.image || def->Asset()->lmapLookupStart != expected.m_lmap_lookup_start
                || def->Asset()->attenuation.image->width != expected.m_image_width)
                definitionMismatches++;
        }
        CHECK(fieldMismatches == 0u);
        CHECK(definitionMismatches == 0u);

        auto lightDefAssets = 0u, images = 0u;
        for ([[maybe_unused]] const auto* asset : loaded->m_pools.PoolAssets<IW4::AssetLightDef>())
            lightDefAssets++;
        for ([[maybe_unused]] const auto* asset : loaded->m_pools.PoolAssets<IW4::AssetImage>())
            images++;
        std::string names;
        for (const auto& name : definitions)
            names += name + " ";
        Line("convert",
             map,
             "written",
             std::format("lights={} fieldMismatches={} definitionMismatches={} definitions=({}) lightDefAssets={} images={}",
                         world.primaryLightCount,
                         fieldMismatches,
                         definitionMismatches,
                         names,
                         lightDefAssets,
                         images));
    }
}
