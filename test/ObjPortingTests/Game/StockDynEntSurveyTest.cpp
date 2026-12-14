#include "Game/IW3/IW3.h"
#include "Game/IW4/IW4.h"
#include "Porting/AssetPorter.h"
#include "PortingTestUtils.h"
#include "StockTestUtils.h"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <format>
#include <iostream>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace fs = std::filesystem;
using namespace stock_test;

namespace
{
    std::vector<std::string> Maps(const fs::path& directory)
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

    template<typename Asset_t> std::string NameOf(const Asset_t* asset)
    {
        if (!asset)
            return "-";
        if constexpr (requires { asset->name; })
            return asset->name ? asset->name : "?";
        else
            return asset->info.name ? asset->info.name : "?";
    }

    template<typename Def_t> std::string Common(const Def_t& def)
    {
        return std::format(
            "type={}\tmodel={}\tbrush={}\tphysBrush={}\tfx={}\tpreset={}\thealth={}\tcontents=0x{:x}\tmass={},{},{}|{},{},{}|{},{},{}\tquat={},{},{},{}\t"
            "origin={},{},{}",
            static_cast<int>(def.type),
            NameOf(def.xModel),
            def.brushModel,
            def.physicsBrushModel,
            NameOf(def.destroyFx),
            NameOf(def.physPreset),
            def.health,
            def.contents,
            def.mass.centerOfMass[0],
            def.mass.centerOfMass[1],
            def.mass.centerOfMass[2],
            def.mass.momentsOfInertia[0],
            def.mass.momentsOfInertia[1],
            def.mass.momentsOfInertia[2],
            def.mass.productsOfInertia[0],
            def.mass.productsOfInertia[1],
            def.mass.productsOfInertia[2],
            def.pose.quat[0],
            def.pose.quat[1],
            def.pose.quat[2],
            def.pose.quat[3],
            def.pose.origin[0],
            def.pose.origin[1],
            def.pose.origin[2]);
    }

    std::string Pieces(const IW3::XModelPieces* pieces)
    {
        if (!pieces)
            return "-";
        auto text = std::format("{}:{}", pieces->name ? pieces->name : "?", pieces->numpieces);
        for (auto i = 0; i < pieces->numpieces && pieces->pieces; i++)
            text += std::format(
                ";{}@{},{},{}", NameOf(pieces->pieces[i].model), pieces->pieces[i].offset[0], pieces->pieces[i].offset[1], pieces->pieces[i].offset[2]);
        return text;
    }

    template<typename ClipMap_t> void Lists(const std::string& game, const std::string& map, const ClipMap_t& cm)
    {
        std::cout << std::format(
            "DYNMAP\t{}\t{}\tcounts={},{}\tcmodels={}\tbrushes={}\n", game, map, cm.dynEntCount[0], cm.dynEntCount[1], cm.numSubModels, cm.numBrushes);
        for (auto list = 0u; list < 2u; list++)
        {
            for (auto i = 0u; i < cm.dynEntCount[list]; i++)
            {
                const auto& def = cm.dynEntDefList[list][i];
                std::string extra;
                if constexpr (std::is_same_v<ClipMap_t, IW3::clipMap_t>)
                    extra = std::format("\tpieces={}", Pieces(def.destroyPieces));
                std::cout << std::format("DYNENT\t{}\t{}\t{}\t{}\t{}{}\n", game, map, list, i, Common(def), extra);
            }
        }
    }
} // namespace

TEST_CASE("Stock dynamic entities", "[.stock][survey][dynent]")
{
    const auto* root3 = std::getenv("OAT_IW3_PATH");
    const auto* root4 = std::getenv("OAT_IW4_PATH");
    if (!root3 || !root4)
        SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

    const auto directory3 = fs::path(root3) / "zone" / "english";
    for (const auto& map : Maps(directory3))
    {
        const auto zone = LoadStockZone(directory3, map);
        for (const auto* asset : zone->m_pools.PoolAssets<IW3::AssetClipMapPvs>())
            if (!asset->IsReference())
                Lists("iw3", map, *asset->Asset());
    }

    const auto directory4 = fs::path(root4) / "zone" / "english";
    for (const auto& map : Maps(directory4))
    {
        const auto zone = LoadStockZone(directory4, map);
        for (const auto* asset : zone->m_pools.PoolAssets<IW4::AssetClipMapMp>())
            if (!asset->IsReference())
                Lists("iw4", map, *asset->Asset());
    }
}

TEST_CASE("Stock IW4 effects worlds", "[.stock][survey][fxworld]")
{
    const auto* root4 = std::getenv("OAT_IW4_PATH");
    if (!root4)
        SKIP("OAT_IW4_PATH must be set");

    const auto directory4 = fs::path(root4) / "zone" / "english";
    for (const auto& map : Maps(directory4))
    {
        const auto zone = LoadStockZone(directory4, map);
        for (const auto* asset : zone->m_pools.PoolAssets<IW4::AssetFxWorld>())
        {
            if (asset->IsReference())
                continue;
            const auto& glass = asset->Asset()->glassSys;
            std::cout << std::format("FXWORLD\t{}\t{}\ttime={},{}\tdefs={}\tpieceLimit={}\tpieceWords={}\tinitPieces={}\tcells={}\tactive={}\tfirstFree={}\t"
                                     "geoLimit={}\tgeo={}\tinitGeo={}\tptrs={}{}{}{}{}{}{}{}{}{}{}{}{}\tcompact={}\tinitCount={}\tchance={}\tlastDelete={}\n",
                                     map,
                                     asset->m_name,
                                     glass.time,
                                     glass.prevTime,
                                     glass.defCount,
                                     glass.pieceLimit,
                                     glass.pieceWordCount,
                                     glass.initPieceCount,
                                     glass.cellCount,
                                     glass.activePieceCount,
                                     glass.firstFreePiece,
                                     glass.geoDataLimit,
                                     glass.geoDataCount,
                                     glass.initGeoDataCount,
                                     glass.defs ? 1 : 0,
                                     glass.piecePlaces ? 1 : 0,
                                     glass.pieceStates ? 1 : 0,
                                     glass.pieceDynamics ? 1 : 0,
                                     glass.geoData ? 1 : 0,
                                     glass.isInUse ? 1 : 0,
                                     glass.cellBits ? 1 : 0,
                                     glass.visData ? 1 : 0,
                                     glass.linkOrg ? 1 : 0,
                                     glass.halfThickness ? 1 : 0,
                                     glass.lightingHandles ? 1 : 0,
                                     glass.initPieceStates ? 1 : 0,
                                     glass.initGeoData ? 1 : 0,
                                     glass.needToCompactData ? 1 : 0,
                                     static_cast<int>(glass.initCount),
                                     glass.effectChanceAccum,
                                     glass.lastPieceDeletionTime);
        }
    }
}

namespace
{
    bool SameGlass(const IW4::FxGlassSystem& a, const IW4::FxGlassSystem& b)
    {
        return a.time == b.time && a.prevTime == b.prevTime && a.defCount == b.defCount && a.pieceLimit == b.pieceLimit && a.pieceWordCount == b.pieceWordCount
               && a.initPieceCount == b.initPieceCount && a.cellCount == b.cellCount && a.activePieceCount == b.activePieceCount
               && a.firstFreePiece == b.firstFreePiece && a.geoDataLimit == b.geoDataLimit && a.geoDataCount == b.geoDataCount
               && a.initGeoDataCount == b.initGeoDataCount && !a.defs == !b.defs && !a.piecePlaces == !b.piecePlaces && !a.pieceStates == !b.pieceStates
               && !a.pieceDynamics == !b.pieceDynamics && !a.geoData == !b.geoData && !a.isInUse == !b.isInUse && !a.cellBits == !b.cellBits
               && !a.visData == !b.visData && !a.linkOrg == !b.linkOrg && !a.halfThickness == !b.halfThickness && !a.lightingHandles == !b.lightingHandles
               && !a.initPieceStates == !b.initPieceStates && !a.initGeoData == !b.initGeoData && a.needToCompactData == b.needToCompactData
               && a.initCount == b.initCount && a.effectChanceAccum == b.effectChanceAccum && a.lastPieceDeletionTime == b.lastPieceDeletionTime;
    }
} // namespace

TEST_CASE("IW3 game worlds give IW4 the empty effects world of the native maps without glass", "[.stock][porting][iw3][iw4][fxworld]")
{
    const auto* root3 = std::getenv("OAT_IW3_PATH");
    const auto* root4 = std::getenv("OAT_IW4_PATH");
    if (!root3 || !root4)
        SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

    const auto directory3 = fs::path(root3) / "zone" / "english";
    const auto directory4 = fs::path(root4) / "zone" / "english";
    std::vector<IW4::FxGlassSystem> native;
    std::vector<std::unique_ptr<Zone>> stockZones;
    for (const auto* name : {"mp_rust", "mp_brecourt"})
    {
        const auto& zone = stockZones.emplace_back(LoadStockZone(directory4, name));
        const auto* asset = zone->m_pools.GetAsset<IW4::AssetFxWorld>(std::format("maps/mp/{}.d3dbsp", name));
        REQUIRE(asset);
        native.emplace_back(asset->Asset()->glassSys);
    }
    REQUIRE(SameGlass(native[0], native[1]));
    CHECK(!native[0].defs);
    CHECK(native[0].firstFreePiece == 0xFFFFu);
    const auto common = LoadStockZone(directory4, "common_mp");
    const auto code = LoadStockZone(directory4, "code_post_gfx_mp");

    auto converted = 0u;
    for (const auto& map : Maps(directory3))
    {
        CAPTURE(map);
        std::vector<std::unique_ptr<Zone>> dependencies;
        std::vector<const Zone*> dependencyZones;
        for (const auto& name : DependencyZones(map))
            dependencyZones.emplace_back(dependencies.emplace_back(LoadStockZone(directory3, name)).get());
        auto zone = LoadStockZone(directory3, map);
        const auto bsp = std::format("maps/mp/{}.d3dbsp", map);
        porting_test::Destination destination(GameId::IW4, map);
        {
            porting::AssetPorter porter(
                porting::SourceScope(*zone, dependencyZones), destination.m_context, porting::DestinationStock({code.get(), common.get()}));
            const auto ported = porter.Port<IW3::AssetGameWorldMp>(bsp);
            if (!ported)
                FAIL(ported.error());
            porter.Complete();
        }
        zone.reset();
        dependencies.clear();

        const auto loaded = porting_test::WriteAndLoad(destination);
        const auto* game = loaded->m_pools.GetAsset<IW4::AssetGameWorldMp>(bsp);
        const auto* effects = loaded->m_pools.GetAsset<IW4::AssetFxWorld>(bsp);
        REQUIRE(game);
        REQUIRE(effects);
        CHECK(std::string(effects->Asset()->name) == bsp);
        CHECK(SameGlass(effects->Asset()->glassSys, native[0]));
        REQUIRE(game->Asset()->g_glassData);
        CHECK(game->Asset()->g_glassData->pieceCount == 0u);
        CHECK(game->Asset()->g_glassData->glassNameCount == 0u);
        converted++;
        std::cout << std::format("FXWORLDPORT\t{}\tequal\n", map);
    }
    CHECK(converted == 21u);
}

namespace
{
    std::vector<std::map<std::string, std::string>> ParseEntities(const char* text, const int length)
    {
        std::vector<std::map<std::string, std::string>> entities;
        if (!text || length <= 0)
            return entities;
        const std::string_view source(text, static_cast<std::size_t>(length));
        std::map<std::string, std::string>* current = nullptr;
        std::vector<std::string> tokens;
        for (std::size_t i = 0; i < source.size(); i++)
        {
            const auto c = source[i];
            if (c == '{')
                current = &entities.emplace_back();
            else if (c == '}')
                current = nullptr;
            else if (c == '"' && current)
            {
                const auto end = source.find('"', i + 1);
                if (end == std::string_view::npos)
                    break;
                tokens.emplace_back(source.substr(i + 1, end - i - 1));
                i = end;
                if (tokens.size() == 2)
                {
                    (*current)[tokens[0]] = tokens[1];
                    tokens.clear();
                }
            }
        }
        return entities;
    }

    template<typename MapEnts_t> void SurveyEntities(const std::string& game, const std::string& map, const MapEnts_t& ents, const unsigned subModels)
    {
        const auto entities = ParseEntities(ents.entityString, ents.numEntityChars);
        std::map<std::string, unsigned> classes;
        std::map<std::string, unsigned> inlineClasses;
        std::map<std::string, unsigned> keys;
        auto maxInline = -1;
        auto inlineCount = 0u;
        for (const auto& entity : entities)
        {
            const auto classname = entity.contains("classname") ? entity.at("classname") : std::string("-");
            classes[classname]++;
            for (const auto& [key, value] : entity)
                keys[key]++;
            if (entity.contains("model") && entity.at("model").starts_with('*'))
            {
                inlineCount++;
                inlineClasses[classname]++;
                maxInline = std::max(maxInline, std::atoi(entity.at("model").c_str() + 1));
            }
        }
        std::string extra;
        if constexpr (requires { ents.trigger; })
        {
            extra = std::format("\ttriggers={} hulls={} slabs={} stages={}",
                                ents.trigger.count,
                                ents.trigger.hullCount,
                                ents.trigger.slabCount,
                                static_cast<int>(ents.stageCount));
            for (auto i = 0; i < ents.stageCount; i++)
                extra += std::format("\tstage {} \"{}\" trigger={} sun={} origin={},{},{}",
                                     i,
                                     ents.stages[i].name ? ents.stages[i].name : "",
                                     ents.stages[i].triggerIndex,
                                     static_cast<int>(ents.stages[i].sunPrimaryLightIndex),
                                     ents.stages[i].origin[0],
                                     ents.stages[i].origin[1],
                                     ents.stages[i].origin[2]);
            for (auto i = 0u; i < ents.trigger.count; i++)
                std::cout << std::format("MAPTRIGGER\t{}\t{}\t{}\tcontents=0x{:x}\thulls={}\tfirst={}\n",
                                         game,
                                         map,
                                         i,
                                         static_cast<unsigned>(ents.trigger.models[i].contents),
                                         ents.trigger.models[i].hullCount,
                                         ents.trigger.models[i].firstHull);
        }
        std::cout << std::format("MAPENTS\t{}\t{}\tentities={}\tchars={}\tsubModels={}\tinline={}\tmaxInline={}{}\n",
                                 game,
                                 map,
                                 entities.size(),
                                 ents.numEntityChars,
                                 subModels,
                                 inlineCount,
                                 maxInline,
                                 extra);
        for (const auto& [name, count] : classes)
            std::cout << std::format("MAPCLASS\t{}\t{}\t{}\t{}\t{}\n", game, map, name, count, inlineClasses.contains(name) ? inlineClasses.at(name) : 0u);
        for (const auto& [name, count] : keys)
            std::cout << std::format("MAPKEY\t{}\t{}\t{}\t{}\n", game, map, name, count);
        for (const auto& entity : entities)
        {
            std::string line;
            for (const auto& [key, value] : entity)
                line += std::format("{}={};", key, value);
            std::cout << std::format("MAPENT\t{}\t{}\t{}\n", game, map, line);
        }
    }
} // namespace

TEST_CASE("Stock map entities", "[.stock][survey][mapents]")
{
    const auto* root3 = std::getenv("OAT_IW3_PATH");
    const auto* root4 = std::getenv("OAT_IW4_PATH");
    if (!root3 || !root4)
        SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

    const auto directory3 = fs::path(root3) / "zone" / "english";
    for (const auto& map : Maps(directory3))
    {
        const auto zone = LoadStockZone(directory3, map);
        const auto bsp = std::format("maps/mp/{}.d3dbsp", map);
        const auto* ents = zone->m_pools.GetAsset<IW3::AssetMapEnts>(bsp);
        const auto* cm = zone->m_pools.GetAsset<IW3::AssetClipMapPvs>(bsp);
        if (ents && cm)
            SurveyEntities("iw3", map, *ents->Asset(), cm->Asset()->numSubModels);
    }

    const auto directory4 = fs::path(root4) / "zone" / "english";
    for (const auto& map : Maps(directory4))
    {
        const auto zone = LoadStockZone(directory4, map);
        const auto bsp = std::format("maps/mp/{}.d3dbsp", map);
        const auto* ents = zone->m_pools.GetAsset<IW4::AssetMapEnts>(bsp);
        const auto* cm = zone->m_pools.GetAsset<IW4::AssetClipMapMp>(bsp);
        if (ents && cm)
            SurveyEntities("iw4", map, *ents->Asset(), cm->Asset()->numSubModels);
    }
}
