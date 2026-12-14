#include "Game/IW3/IW3.h"
#include "Game/IW3IW4/EntityString.h"
#include "Game/IW3IW4/TriggerGeometry.h"
#include "Game/IW3IW4/WorldBrushPlan.h"
#include "Game/IW4/IW4.h"
#include "Porting/AssetPorter.h"
#include "PortingTestUtils.h"
#include "StockTestUtils.h"
#include "TriggerQueries.h"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <format>
#include <iostream>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace fs = std::filesystem;
using namespace stock_test;
using namespace porting::iw3_iw4;

namespace
{
    std::vector<std::string> SurveyMaps(const fs::path& directory)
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

    std::string Escaped(const std::string_view text)
    {
        std::string out;
        for (const auto c : text.substr(0u, std::min<std::size_t>(text.size(), 160u)))
            out += c == '\n' ? std::string("\\n") : c == '\t' ? std::string("\\t") : std::string(1u, c);
        return out;
    }

    template<typename Zone_t> std::map<std::string, std::set<std::string>> AssetNames(const Zone_t& zone, const bool iw3)
    {
        std::map<std::string, std::set<std::string>> names;
        const auto add = [&names](const std::string& type, const char* name)
        {
            if (name && *name)
                names[XAssetInfoGeneric::NormalizeAssetName(name)].emplace(type);
        };
        if (iw3)
        {
            for (const auto* a : zone.m_pools.template PoolAssets<IW3::AssetXModel>())
                add("xmodel", a->Asset()->name);
            for (const auto* a : zone.m_pools.template PoolAssets<IW3::AssetFx>())
                add("fx", a->Asset()->name);
            for (const auto* a : zone.m_pools.template PoolAssets<IW3::AssetSound>())
                add("sound", a->Asset()->aliasName);
            for (const auto* a : zone.m_pools.template PoolAssets<IW3::AssetMaterial>())
                add("material", a->Asset()->info.name);
            for (const auto* a : zone.m_pools.template PoolAssets<IW3::AssetLightDef>())
                add("lightdef", a->Asset()->name);
            for (const auto* a : zone.m_pools.template PoolAssets<IW3::AssetWeapon>())
                add("weapon", a->Asset()->szInternalName);
            for (const auto* a : zone.m_pools.template PoolAssets<IW3::AssetRawFile>())
                add("rawfile", a->Asset()->name);
        }
        else
        {
            for (const auto* a : zone.m_pools.template PoolAssets<IW4::AssetXModel>())
                add("xmodel", a->Asset()->name);
            for (const auto* a : zone.m_pools.template PoolAssets<IW4::AssetFx>())
                add("fx", a->Asset()->name);
            for (const auto* a : zone.m_pools.template PoolAssets<IW4::AssetSound>())
                add("sound", a->Asset()->aliasName);
            for (const auto* a : zone.m_pools.template PoolAssets<IW4::AssetMaterial>())
                add("material", a->Asset()->info.name);
            for (const auto* a : zone.m_pools.template PoolAssets<IW4::AssetLightDef>())
                add("lightdef", a->Asset()->name);
            for (const auto* a : zone.m_pools.template PoolAssets<IW4::AssetWeapon>())
                add("weapon", a->Asset()->szInternalName);
            for (const auto* a : zone.m_pools.template PoolAssets<IW4::AssetRawFile>())
                add("rawfile", a->Asset()->name);
        }
        return names;
    }

    template<typename MapEnts_t, typename Zone_t>
    void SurveyStrings(const std::string& game, const std::string& map, const MapEnts_t& ents, const Zone_t& zone, const bool iw3)
    {
        const std::string_view raw(ents.entityString, static_cast<std::size_t>(std::max(ents.numEntityChars, 0)));
        const auto length = static_cast<int>(std::strlen(ents.entityString));
        const auto parsed = ParseEntityString(raw);
        if (!parsed)
        {
            std::cout << std::format("MAPSTRING\t{}\t{}\tFAIL\t{}\n", game, map, parsed.error());
            return;
        }
        const auto serialized = SerializeEntities(*parsed);
        const auto reparsed = serialized ? ParseEntityString(*serialized) : std::unexpected(serialized.error());
        const auto roundTrip = reparsed && *reparsed == *parsed;
        const auto identical = serialized && *serialized + '\0' == std::string(raw);
        auto repeated = 0u;
        auto maxPairs = 0u;
        auto maxChars = 0u;
        std::map<std::string, unsigned> repeatedKeys;
        for (const auto& entity : *parsed)
        {
            std::set<std::string> seen;
            auto chars = 0u;
            auto entityRepeats = false;
            for (const auto& [key, value] : entity.m_properties)
            {
                std::string lowered(key);
                std::ranges::transform(lowered, lowered.begin(), ::tolower);
                if (!seen.emplace(lowered).second)
                {
                    entityRepeats = true;
                    repeatedKeys[lowered]++;
                }
                chars += static_cast<unsigned>(key.size() + value.size() + 2u);
            }
            repeated += entityRepeats ? 1u : 0u;
            maxPairs = std::max(maxPairs, static_cast<unsigned>(entity.m_properties.size()));
            maxChars = std::max(maxChars, chars);
        }
        std::string repeatedText;
        for (const auto& [key, count] : repeatedKeys)
            repeatedText += std::format("{}:{} ", key, count);
        std::cout << std::format(
            "MAPSTRING\t{}\t{}\tOK\tentities={}\tchars={}\tstrlen={}\troundTrip={}\tidentical={}\trepeated={}\t{}\tmaxPairs={}\tmaxChars={}"
            "\thead={}\ttail={}\n",
            game,
            map,
            parsed->size(),
            ents.numEntityChars,
            length,
            roundTrip,
            identical,
            repeated,
            repeatedText.empty() ? "-" : repeatedText,
            maxPairs,
            maxChars,
            Escaped(raw.substr(0u, 120u)),
            Escaped(raw.substr(raw.size() > 40u ? raw.size() - 40u : 0u)));

        const auto names = AssetNames(zone, iw3);
        std::map<std::pair<std::string, std::string>, std::map<std::string, unsigned>> references;
        std::map<std::pair<std::string, std::string>, unsigned> totals;
        for (const auto& entity : *parsed)
        {
            const auto classname = entity.Classname();
            for (const auto& [key, value] : entity.m_properties)
            {
                std::string lowered(key);
                std::ranges::transform(lowered, lowered.begin(), ::tolower);
                totals[{classname, lowered}]++;
                const auto found = names.find(XAssetInfoGeneric::NormalizeAssetName(value));
                if (found != names.end())
                {
                    for (const auto& type : found->second)
                        references[{classname, lowered}][type]++;
                }
            }
        }
        for (const auto& [where, total] : totals)
        {
            std::string types;
            if (references.contains(where))
            {
                for (const auto& [type, count] : references.at(where))
                    types += std::format("{}:{} ", type, count);
            }
            std::cout << std::format("MAPKEYREF\t{}\t{}\t{}\t{}\t{}\t{}\n", game, map, where.first, where.second, total, types.empty() ? "-" : types);
        }
    }

    float Support(const IW4::Bounds& box, const float* dir, const float sign)
    {
        auto value = 0.0f;
        for (auto a = 0; a < 3; a++)
            value += dir[a] * box.midPoint.v[a] + sign * std::fabs(dir[a]) * box.halfSize.v[a];
        return value;
    }

    void SurveySlabs(const std::string& map, const IW4::MapEnts& ents)
    {
        auto slabs = 0u;
        auto lowInside = 0u;
        auto highInside = 0u;
        auto bothInside = 0u;
        auto neither = 0u;
        auto unit = 0u;
        auto hullContentsDiffer = 0u;
        auto modelContents = std::map<unsigned, unsigned>();
        auto worstLowOutside = 0.0f;
        auto worstHighOutside = 0.0f;
        for (auto m = 0u; m < ents.trigger.count; m++)
        {
            const auto& model = ents.trigger.models[m];
            modelContents[static_cast<unsigned>(model.contents)]++;
            for (auto h = 0u; h < model.hullCount; h++)
            {
                const auto& hull = ents.trigger.hulls[model.firstHull + h];
                if (hull.contents != model.contents)
                    hullContentsDiffer++;
                for (auto s = 0u; s < hull.slabCount; s++)
                {
                    const auto& slab = ents.trigger.slabs[hull.firstSlab + s];
                    slabs++;
                    const auto length = std::sqrt(slab.dir[0] * slab.dir[0] + slab.dir[1] * slab.dir[1] + slab.dir[2] * slab.dir[2]);
                    if (std::fabs(length - 1.0f) < 1e-4f)
                        unit++;
                    const auto low = slab.midPoint - slab.halfSize;
                    const auto high = slab.midPoint + slab.halfSize;
                    const auto boxLow = Support(hull.bounds, slab.dir, -1.0f);
                    const auto boxHigh = Support(hull.bounds, slab.dir, 1.0f);
                    const auto lowBinds = low > boxLow + 0.01f;
                    const auto highBinds = high < boxHigh - 0.01f;
                    if (lowBinds && highBinds)
                        bothInside++;
                    else if (lowBinds)
                        lowInside++;
                    else if (highBinds)
                        highInside++;
                    else
                        neither++;
                    if (!lowBinds)
                        worstLowOutside = std::max(worstLowOutside, boxLow - low);
                    if (!highBinds)
                        worstHighOutside = std::max(worstHighOutside, high - boxHigh);
                }
            }
        }
        std::string contents;
        for (const auto& [value, count] : modelContents)
            contents += std::format("0x{:x}:{} ", value, count);
        std::cout << std::format(
            "IW4SLABS\t{}\tmodels={}\thulls={}\tslabs={}\tunit={}\tboth={}\tlowOnly={}\thighOnly={}\tneither={}\tbeyondLow={}\tbeyondHigh={}"
            "\thullContentsDiffer={}\tcontents={}\n",
            map,
            ents.trigger.count,
            ents.trigger.hullCount,
            slabs,
            unit,
            bothInside,
            lowInside,
            highInside,
            neither,
            worstLowOutside,
            worstHighOutside,
            hullContentsDiffer,
            contents);
    }

    void SubmodelBrushes(const IW3::clipMap_t& cm, const unsigned node, std::vector<unsigned>& brushes, std::string& shape, std::set<unsigned>& visited)
    {
        if (node >= cm.leafbrushNodesCount || visited.size() > 4096u)
        {
            shape += "!";
            return;
        }
        if (!visited.emplace(node).second)
        {
            shape += std::format("@{}", node);
            return;
        }
        const auto& n = cm.leafbrushNodes[node];
        if (n.leafBrushCount > 0)
        {
            shape += std::format("L{}", n.leafBrushCount);
            for (auto i = 0; i < n.leafBrushCount; i++)
                brushes.emplace_back(n.data.leaf.brushes[i]);
            return;
        }
        shape += std::format("({}:", n.leafBrushCount);
        SubmodelBrushes(cm, node + n.data.children.childOffset[0], brushes, shape, visited);
        shape += ",";
        SubmodelBrushes(cm, node + n.data.children.childOffset[1], brushes, shape, visited);
        shape += ")";
    }

    void SurveyTriggerModels(const std::string& map, const IW3::MapEnts& ents, const IW3::clipMap_t& cm, const IW3::GfxWorld* world)
    {
        const auto parsed = ParseEntityString(std::string_view(ents.entityString, static_cast<std::size_t>(ents.numEntityChars)));
        if (!parsed)
            return;
        std::map<unsigned, std::vector<std::string>> users;
        for (const auto& entity : *parsed)
        {
            for (const auto& [key, value] : entity.m_properties)
            {
                if (SameKey(key, "model") && value.starts_with('*'))
                    users[static_cast<unsigned>(std::atoi(value.c_str() + 1))].emplace_back(entity.Classname());
            }
        }
        for (auto i = 1u; i < cm.numSubModels; i++)
        {
            const auto& model = cm.cmodels[i];
            std::vector<unsigned> brushes;
            std::string shape;
            std::set<unsigned> visited;
            SubmodelBrushes(cm, static_cast<unsigned>(model.leaf.leafBrushNode), brushes, shape, visited);
            auto sides = 0u;
            auto paired = 0u;
            std::string contents;
            std::set<int> brushContents;
            for (const auto b : brushes)
            {
                if (b >= cm.numBrushes)
                    continue;
                const auto& brush = cm.brushes[b];
                brushContents.emplace(brush.contents);
                sides += brush.numsides;
                for (auto s = 0u; s < brush.numsides; s++)
                {
                    const auto* n = brush.sides[s].plane->normal;
                    for (auto t = 0u; t < brush.numsides; t++)
                    {
                        const auto* m = brush.sides[t].plane->normal;
                        if (t != s && std::fabs(n[0] + m[0]) < 1e-5f && std::fabs(n[1] + m[1]) < 1e-5f && std::fabs(n[2] + m[2]) < 1e-5f)
                        {
                            paired++;
                            break;
                        }
                    }
                }
            }
            for (const auto c : brushContents)
                contents += std::format("0x{:x} ", static_cast<unsigned>(c));
            std::string userText;
            for (const auto& user : users[i])
                userText += user + " ";
            const auto surfaces = world && static_cast<int>(i) < world->modelCount ? world->models[i].surfaceCount : -1;
            std::cout << std::format(
                "IW3SUBMODEL\t{}\t{}\tusers={}\tbrushes={}\tsides={}\tpaired={}\tcontents={}\tsurfaces={}\tleafContents=0x{:x}\tshape={}\n",
                map,
                i,
                userText.empty() ? "-" : userText,
                brushes.size(),
                sides,
                paired,
                contents.empty() ? "-" : contents,
                surfaces,
                static_cast<unsigned>(model.leaf.brushContents),
                shape.size() > 60u ? shape.substr(0u, 60u) + "..." : shape);
        }
    }
} // namespace

TEST_CASE("Stock map entity strings", "[.stock][survey][mapents]")
{
    const auto* root3 = std::getenv("OAT_IW3_PATH");
    const auto* root4 = std::getenv("OAT_IW4_PATH");
    if (!root3 || !root4)
        SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

    const auto directory3 = fs::path(root3) / "zone" / "english";
    for (const auto& map : SurveyMaps(directory3))
    {
        const auto zone = LoadStockZone(directory3, map);
        const auto bsp = std::format("maps/mp/{}.d3dbsp", map);
        const auto* ents = zone->m_pools.GetAsset<IW3::AssetMapEnts>(bsp);
        const auto* cm = zone->m_pools.GetAsset<IW3::AssetClipMapPvs>(bsp);
        const auto* world = zone->m_pools.GetAsset<IW3::AssetGfxWorld>(bsp);
        if (!ents || !cm)
            continue;
        SurveyStrings("iw3", map, *ents->Asset(), *zone, true);
        SurveyTriggerModels(map, *ents->Asset(), *cm->Asset(), world ? world->Asset() : nullptr);
    }

    const auto directory4 = fs::path(root4) / "zone" / "english";
    for (const auto& map : SurveyMaps(directory4))
    {
        const auto zone = LoadStockZone(directory4, map);
        const auto bsp = std::format("maps/mp/{}.d3dbsp", map);
        const auto* ents = zone->m_pools.GetAsset<IW4::AssetMapEnts>(bsp);
        if (!ents)
            continue;
        SurveyStrings("iw4", map, *ents->Asset(), *zone, false);
        SurveySlabs(map, *ents->Asset());
    }
}

namespace
{
    std::string ConfigurationKey(const MapEntity& entity, const std::size_t index)
    {
        const auto inlineModel = InlineModelOf(entity);
        if (!inlineModel || *inlineModel)
            return std::format("{}#{}", entity.Classname(), index);
        auto key = entity.Classname();
        for (const auto* name : {"model", "def", "weaponinfo"})
        {
            if (const auto* value = entity.Last(name))
                key += std::format("|{}={}", name, XAssetInfoGeneric::NormalizeAssetName(*value));
        }
        return key;
    }

    void Report(const std::string& map, const std::string& kind, const std::string& text)
    {
        std::cout << std::format("MAPENTSPORT\t{}\t{}\t{}\n", map, kind, text);
    }
} // namespace

TEST_CASE("IW3 stock map entities convert to IW4", "[.stock][survey][mapents][zoneshard]")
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

    const auto resources = LoadResources(fs::path(sourceRoot) / "main");
    const auto destinationResources = LoadResources(fs::path(destinationRoot) / "main");
    std::vector<std::unique_ptr<Zone>> stock;
    std::vector<const Zone*> stockZones;
    for (const auto& name : {"code_post_gfx", "code_post_gfx_mp", "common_mp", "localized_common_mp", "localized_code_post_gfx_mp", "mp_brecourt"})
    {
        stock.emplace_back(LoadStockZone(destinationDirectory, name));
        stockZones.emplace_back(stock.back().get());
    }
    if (porting_test::SurveyIw4x())
    {
        auto iw4x = porting::iw3_iw4::CreateIw4xStockZone(porting::DestinationStock(stockZones));
        if (!iw4x)
            FAIL(iw4x.error());
        stockZones.emplace_back(stock.emplace_back(std::move(*iw4x)).get());
    }
    std::vector<const Zone*> mapStockZones = stockZones;
    for (const auto& name : {"mp_afghan", "mp_rundown", "mp_subbase", "mp_terminal", "mp_underpass", "mp_estate"})
    {
        stock.emplace_back(LoadStockZone(destinationDirectory, name));
        mapStockZones.emplace_back(stock.back().get());
    }
    const auto destinationStock = porting_test::SurveyStock(porting::DestinationStock(mapStockZones, destinationResources.get(), stockZones));

    auto index = 0u;
    for (const auto& map : SurveyMaps(sourceDirectory))
    {
        if (index++ % shardCount != shard)
            continue;

        std::vector<std::unique_ptr<Zone>> dependencyZones;
        std::vector<const Zone*> dependencies;
        for (const auto& name : DependencyZones(map))
        {
            dependencyZones.emplace_back(LoadStockZone(sourceDirectory, name));
            dependencies.emplace_back(dependencyZones.back().get());
        }
        const auto zone = LoadStockZone(sourceDirectory, map);
        const auto bsp = std::format("maps/mp/{}.d3dbsp", map);
        const auto* entsAsset = zone->m_pools.GetAsset<IW3::AssetMapEnts>(bsp);
        const auto* clipAsset = zone->m_pools.GetAsset<IW3::AssetClipMapPvs>(bsp);
        REQUIRE(entsAsset);
        REQUIRE(clipAsset);
        const auto& source = *entsAsset->Asset();
        const auto& cm = *clipAsset->Asset();

        {
            porting_test::Destination destination(GameId::IW4, map + "_mapents");
            porting::AssetPorter porter(porting::SourceScope(*zone, dependencies, resources.get()), destination.m_context, destinationStock);
            const auto result = porter.Port<IW3::AssetMapEnts>(bsp);
            Report(map, "full", result ? "converted" : result.error());
            if (result)
            {
                const auto* converted = static_cast<const IW4::MapEnts*>((*result)->m_ptr);
                Report(map,
                       "fullShape",
                       std::format("entities={} chars={} triggers={} hulls={} slabs={} stages={}",
                                   ParseEntityString(std::string_view(converted->entityString, static_cast<std::size_t>(converted->numEntityChars)))
                                       .transform(
                                           [](const std::vector<MapEntity>& e)
                                           {
                                               return e.size();
                                           })
                                       .value_or(0u),
                                   converted->numEntityChars,
                                   converted->trigger.count,
                                   converted->trigger.hullCount,
                                   converted->trigger.slabCount,
                                   static_cast<int>(converted->stageCount)));
            }
        }

        {
            const auto sourceEntities = ParseEntityString(std::string_view(source.entityString, static_cast<std::size_t>(source.numEntityChars)));
            REQUIRE(sourceEntities);
            const auto plan = WorldBrushPlan::Make(cm, &*sourceEntities, nullptr);
            REQUIRE(plan);
            const auto geometry = BuildTriggerGeometry(cm, plan->TriggerSourceModels());
            REQUIRE(geometry);
            IW4::MapTriggers triggers{};
            triggers.count = static_cast<unsigned>(geometry->m_models.size());
            triggers.models = const_cast<IW4::TriggerModel*>(geometry->m_models.data());
            triggers.hullCount = static_cast<unsigned>(geometry->m_hulls.size());
            triggers.hulls = const_cast<IW4::TriggerHull*>(geometry->m_hulls.data());
            triggers.slabCount = static_cast<unsigned>(geometry->m_slabs.size());
            triggers.slabs = const_cast<IW4::TriggerSlab*>(geometry->m_slabs.data());
            trigger_query::Comparison total;
            for (auto t = 0u; t < plan->TriggerSourceModels().size(); t++)
            {
                const auto brushIndices = BrushModelBrushes(cm, plan->TriggerSourceModels()[t]);
                REQUIRE(brushIndices);
                std::vector<const IW3::cbrush_t*> brushes;
                for (const auto b : *brushIndices)
                    brushes.emplace_back(&cm.brushes[b]);
                trigger_query::Comparison comparison;
                trigger_query::Compare(brushes, triggers, t, 20000u, 7u + t, comparison);
                total.m_points += comparison.m_points;
                total.m_inside += comparison.m_inside;
                total.m_boundary_mismatches += comparison.m_boundary_mismatches;
                total.m_point_mismatches += comparison.m_point_mismatches;
                total.m_capsules += comparison.m_capsules;
                total.m_capsule_contacts += comparison.m_capsule_contacts;
                total.m_capsule_misses += comparison.m_capsule_misses;
                total.m_capsule_excess += comparison.m_capsule_excess;
                if (total.m_first_failure.empty() && !comparison.m_first_failure.empty())
                    total.m_first_failure = std::format("trigger {}: {}", t, comparison.m_first_failure);
            }
            Report(map,
                   "triggerQueries",
                   std::format("triggers={} points={} inside={} boundaryMismatches={} pointMismatches={} capsules={} contacts={} misses={} excess={} first={}",
                               plan->TriggerSourceModels().size(),
                               total.m_points,
                               total.m_inside,
                               total.m_boundary_mismatches,
                               total.m_point_mismatches,
                               total.m_capsules,
                               total.m_capsule_contacts,
                               total.m_capsule_misses,
                               total.m_capsule_excess,
                               total.m_first_failure.empty() ? "-" : total.m_first_failure));
            CHECK(total.m_point_mismatches == 0u);
            CHECK(total.m_capsule_misses == 0u);
            CHECK(total.m_capsule_excess == 0u);
        }

        const auto entities = ParseEntityString(std::string_view(source.entityString, static_cast<std::size_t>(source.numEntityChars)));
        REQUIRE(entities);
        std::map<std::string, unsigned> destructibles;
        for (const auto& entity : *entities)
        {
            const auto* type = entity.Last("destructible_type");
            if (!type)
                continue;
            const auto* targetname = entity.Last("targetname");
            const auto* model = entity.Last("model");
            destructibles[std::format("{}|{}|{}|{}", entity.Classname(), targetname ? *targetname : "-", *type, model ? *model : "-")]++;
        }
        for (const auto& [key, count] : destructibles)
            std::cout << std::format("DESTRUCTIBLE\t{}\t{}\t{}\n", map, key, count);

        std::map<std::string, std::vector<std::size_t>> configurations;
        for (auto i = 1uz; i < entities->size(); i++)
            configurations[ConfigurationKey((*entities)[i], i)].emplace_back(i);

        std::map<std::string, std::pair<unsigned, unsigned>> classes;
        std::map<std::string, unsigned> reasons;
        auto supported = 1u;
        auto triggers = 0u, triggersSupported = 0u;
        std::vector<const Zone*> scope{zone.get()};
        scope.insert(scope.end(), dependencies.begin(), dependencies.end());
        classes["worldspawn"] = {1u, 1u};
        for (const auto& [key, members] : configurations)
        {
            const auto& entity = (*entities)[members.front()];
            const auto text = SerializeEntities({entities->front(), entity});
            REQUIRE(text);
            auto variant = porting_test::CreateSourceZone(GameId::IW3, map + "_entity");
            auto* ents = variant->Memory().Alloc<IW3::MapEnts>();
            ents->name = variant->Memory().Dup(bsp.c_str());
            ents->entityString = variant->Memory().Dup(text->c_str());
            ents->numEntityChars = static_cast<int>(text->size() + 1u);
            auto* clip = variant->Memory().Alloc<IW3::clipMap_t>();
            *clip = cm;
            clip->mapEnts = ents;
            variant->m_pools.AddAsset(IW3::ASSET_TYPE_MAP_ENTS, bsp, ents, {}, {}, {});
            variant->m_pools.AddAsset(IW3::ASSET_TYPE_CLIPMAP_PVS, bsp, clip, clipAsset->m_dependencies, {}, {});

            porting_test::Destination alone(GameId::IW4, map + "_entity");
            porting::AssetPorter porter(porting::SourceScope(*variant, scope, resources.get()), alone.m_context, destinationStock);
            const auto result = porter.Port<IW3::AssetMapEnts>(bsp);
            const auto count = static_cast<unsigned>(members.size());
            auto& classCount = classes[entity.Classname().starts_with("weapon_") ? std::string("weapon_*") : entity.Classname()];
            classCount.first += count;
            const auto inlineModel = InlineModelOf(entity);
            const auto trigger = IsBrushTriggerClass(entity.Classname()) && inlineModel && *inlineModel;
            triggers += trigger ? count : 0u;
            if (result)
            {
                supported += count;
                classCount.second += count;
                triggersSupported += trigger ? count : 0u;
                continue;
            }
            reasons[Generalize(result.error())] += count;
            std::cout << std::format("MAPENTSFAIL\t{}\t{}\t{}\t{}\n", map, key, count, result.error());
        }

        std::string classText;
        for (const auto& [name, counts] : classes)
            classText += std::format("{}:{}/{} ", name, counts.second, counts.first);
        std::string reasonText;
        for (const auto& [reason, count] : reasons)
            reasonText += std::format("[{}x] {} | ", count, reason);
        Report(map,
               "coverage",
               std::format("supported={} of {}\ttriggers={} of {}\tclasses={}\treasons={}",
                           supported,
                           entities->size(),
                           triggersSupported,
                           triggers,
                           classText,
                           reasonText.empty() ? "-" : reasonText));
    }
}
