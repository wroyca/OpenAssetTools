#include "Game/IW3/IW3.h"
#include "Game/IW3IW4/EntityString.h"
#include "Game/IW3IW4/Material/Iw4xTechniques.h"
#include "Game/IW3IW4/RawFileText.h"
#include "Game/IW3IW4/ScriptBuiltins.h"
#include "Game/IW3IW4/ScriptReferences.h"
#include "Game/IW3IW4/ScriptTranslation.h"
#include "Game/IW4/IW4.h"
#include "Porting/AssetPorter.h"
#include "PortingTestUtils.h"
#include "StockTestUtils.h"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstdlib>
#include <deque>
#include <filesystem>
#include <format>
#include <iostream>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace fs = std::filesystem;
using namespace stock_test;
using namespace porting::iw3_iw4;

namespace
{
    std::optional<asset_type_t> Iw3TypeOf(const ScriptAssetKind kind)
    {
        switch (kind)
        {
        case ScriptAssetKind::XMODEL:
            return IW3::ASSET_TYPE_XMODEL;
        case ScriptAssetKind::FX:
            return IW3::ASSET_TYPE_FX;
        case ScriptAssetKind::WEAPON:
            return IW3::ASSET_TYPE_WEAPON;
        case ScriptAssetKind::SOUND:
            return IW3::ASSET_TYPE_SOUND;
        case ScriptAssetKind::MATERIAL:
            return IW3::ASSET_TYPE_MATERIAL;
        case ScriptAssetKind::MENU:
            return IW3::ASSET_TYPE_MENU;
        case ScriptAssetKind::STRINGTABLE:
            return IW3::ASSET_TYPE_STRINGTABLE;
        default:
            return std::nullopt;
        }
    }

    std::optional<asset_type_t> Iw4TypeOf(const ScriptAssetKind kind)
    {
        switch (kind)
        {
        case ScriptAssetKind::XMODEL:
            return IW4::ASSET_TYPE_XMODEL;
        case ScriptAssetKind::FX:
            return IW4::ASSET_TYPE_FX;
        case ScriptAssetKind::WEAPON:
            return IW4::ASSET_TYPE_WEAPON;
        case ScriptAssetKind::SOUND:
            return IW4::ASSET_TYPE_SOUND;
        case ScriptAssetKind::MATERIAL:
            return IW4::ASSET_TYPE_MATERIAL;
        case ScriptAssetKind::MENU:
            return IW4::ASSET_TYPE_MENU;
        case ScriptAssetKind::STRINGTABLE:
            return IW4::ASSET_TYPE_STRINGTABLE;
        default:
            return std::nullopt;
        }
    }

    const IW3::RawFile* FindScript(const std::vector<const Zone*>& zones, const std::string& path)
    {
        for (const auto* zone : zones)
        {
            const auto* asset = zone->m_pools.GetAsset<IW3::AssetRawFile>(path);
            if (asset && !asset->IsReference())
                return asset->Asset();
        }
        return nullptr;
    }

    bool HoldsAsset(const std::vector<const Zone*>& zones, const asset_type_t type, const std::string& name)
    {
        for (const auto* zone : zones)
        {
            const auto* asset = zone->m_pools.GetAsset(type, name);
            if (asset && !asset->IsReference())
                return true;
        }
        return false;
    }

    std::optional<std::pair<std::string, std::string>> SoldierTypes(const std::vector<const Zone*>& zones, const std::string& map)
    {
        for (const auto* zone : zones)
        {
            const auto* asset = zone->m_pools.GetAsset<IW3::AssetStringTable>("mp/mapsTable.csv");
            if (!asset || asset->IsReference())
                continue;
            const auto& table = *asset->Asset();
            std::pair<std::string, std::string> types("desert", "desert");
            for (auto row = 0; table.values && table.columnCount >= 3 && row < table.rowCount; row++)
            {
                const auto* values = &table.values[row * table.columnCount];
                if (!values[0] || std::string(values[0]) != map)
                    continue;
                if (values[1] && *values[1])
                    types.first = values[1];
                if (values[2] && *values[2])
                    types.second = values[2];
            }
            return types;
        }
        return std::nullopt;
    }

    void PrintIssues(const std::string& label, const std::string& map, const std::vector<ScriptIssue>& issues)
    {
        for (const auto& issue : issues)
        {
            std::cout << std::format("SCRIPTISSUE\t{}\t{}\t{}\t{}\t{}:{}\t{}\t{}\t{}\n",
                                     label,
                                     map,
                                     ScriptIssueKindName(issue.m_kind),
                                     issue.m_developer     ? "developer"
                                     : issue.m_multiplayer ? "multiplayer"
                                                           : "unreached",
                                     issue.m_path,
                                     issue.m_line,
                                     issue.m_caller,
                                     issue.m_name,
                                     issue.m_detail);
        }
    }

    std::string Join(const std::map<std::string, unsigned>& counts, const std::size_t limit = 40u)
    {
        std::string text;
        auto shown = 0uz;
        for (const auto& [name, count] : counts)
        {
            if (shown++ == limit)
                return text + "...";
            text += std::format("{}:{} ", name, count);
        }
        return text.empty() ? "-" : text;
    }
} // namespace

TEST_CASE("IW3 stock map scripts against IW4", "[.stock][survey][scripts][zoneshard]")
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

    std::vector<std::unique_ptr<Zone>> stock;
    std::vector<const Zone*> stockZones;
    for (const auto& name : {"patch_mp", "code_post_gfx_mp", "common_mp", "localized_common_mp", "localized_code_post_gfx_mp"})
        stockZones.emplace_back(stock.emplace_back(LoadStockZone(destinationDirectory, name)).get());
    auto iw4x = porting::iw3_iw4::CreateIw4xStockZone(porting::DestinationStock(stockZones));
    if (!iw4x)
        FAIL(iw4x.error());
    stockZones.emplace_back(stock.emplace_back(std::move(*iw4x)).get());
    const auto namespaceZones = stockZones;
    for (const auto& name : {"mp_afghan", "mp_brecourt", "mp_rundown", "mp_subbase", "mp_terminal", "mp_underpass", "mp_estate"})
        stockZones.emplace_back(stock.emplace_back(LoadStockZone(destinationDirectory, name)).get());
    const auto destinationResources = LoadIw4xResources(fs::path(destinationRoot) / "main");
    const auto sourceResources = LoadResources(fs::path(sourceRoot) / "main");
    const auto destinationStock =
        porting::DestinationStock(stockZones, destinationResources.get(), namespaceZones).WithCapabilities(porting::iw3_iw4::Iw4xRuntimeCapabilities());

    std::vector<std::string> maps;
    for (const auto& entry : fs::directory_iterator(sourceDirectory))
    {
        const auto stem = entry.path().stem().string();
        if (entry.path().extension() == ".ff" && stem.starts_with("mp_") && !stem.ends_with("_load"))
            maps.emplace_back(stem);
    }
    std::ranges::sort(maps);

    auto index = 0u;
    for (const auto& map : maps)
    {
        if (index++ % shardCount != shard)
            continue;

        std::vector<std::unique_ptr<Zone>> dependencyZones;
        std::vector<const Zone*> scope;
        const auto zone = LoadStockZone(sourceDirectory, map);
        scope.emplace_back(zone.get());
        for (const auto& name : DependencyZones(map))
            scope.emplace_back(dependencyZones.emplace_back(LoadStockZone(sourceDirectory, name)).get());

        {
            porting_test::Destination destination(GameId::IW4, map + "_script");
            porting::AssetPorter porter(porting::SourceScope(*zone, std::vector<const Zone*>(scope.begin() + 1, scope.end()), sourceResources.get()),
                                        destination.m_context,
                                        destinationStock);
            if (const auto* prefix = std::getenv("OAT_SURVEY_MAP_PREFIX"))
                REQUIRE_FALSE(porter.RenameMap(map, std::string(prefix) + map.substr(3)));
            const auto result = porter.Port<IW3::AssetRawFile>(std::format("maps/mp/{}.gsc", map));
            std::cout << std::format("SCRIPTPORT\t{}\t{}\n", map, result ? std::string("converted") : result.error());
        }

        if (const auto* mapEnts = zone->m_pools.GetAsset<IW3::AssetMapEnts>(std::format("maps/mp/{}.d3dbsp", map));
            mapEnts && !mapEnts->IsReference() && std::string_view(mapEnts->Asset()->entityString).contains("\"destructible\""))
        {
            auto probe = porting_test::CreateSourceZone(GameId::IW3, map);
            auto& memory = probe->Memory();
            const std::string text = "main()\n{\n\tmaps\\mp\\_load::main();\n}\n";
            auto* script = memory.Alloc<IW3::RawFile>();
            script->name = memory.Dup(std::format("maps/mp/{}.gsc", map).c_str());
            script->len = static_cast<int>(text.size());
            script->buffer = memory.Dup(text.c_str());
            probe->m_pools.AddAsset(IW3::ASSET_TYPE_RAWFILE, script->name, script, {}, {}, {});
            auto* ents = memory.Alloc<IW3::MapEnts>();
            *ents = *mapEnts->Asset();
            ents->name = memory.Dup(mapEnts->Asset()->name);
            probe->m_pools.AddAsset(IW3::ASSET_TYPE_MAP_ENTS, ents->name, ents, {}, {}, {});

            std::vector<const Zone*> probeScope(scope.begin(), scope.end());
            porting_test::Destination destination(GameId::IW4, map + "_service");
            porting::AssetPorter porter(porting::SourceScope(*probe, probeScope, sourceResources.get()), destination.m_context, destinationStock);
            if (const auto* prefix = std::getenv("OAT_SURVEY_MAP_PREFIX"))
                REQUIRE_FALSE(porter.RenameMap(map, std::string(prefix) + map.substr(3)));
            const auto result = porter.Port<IW3::AssetRawFile>(std::format("maps/mp/{}.gsc", map));
            auto models = 0uz, effects = 0uz, sounds = 0uz;
            if (result)
            {
                models = destination.m_zone->m_pools.PoolAssets<IW4::AssetXModel>().size();
                effects = destination.m_zone->m_pools.PoolAssets<IW4::AssetFx>().size();
                sounds = destination.m_zone->m_pools.PoolAssets<IW4::AssetSound>().size();
            }
            std::cout << std::format("SCRIPTSERVICEPORT\t{}\t{}\tmodels={} effects={} sounds={}\n",
                                     map,
                                     result ? std::string("converted") : result.error(),
                                     models,
                                     effects,
                                     sounds);
        }

        {
            const auto root = std::format("maps/mp/{}.gsc", map);
            const ScriptSourceLookup lookup = [&scope, &zone](const std::string& path) -> std::optional<ScriptSource>
            {
                for (const auto* candidate : scope)
                {
                    const auto* asset = candidate->m_pools.GetAsset<IW3::AssetRawFile>(path);
                    if (!asset || asset->IsReference() || !asset->Asset()->buffer)
                        continue;
                    return ScriptSource{std::string(asset->Asset()->buffer, static_cast<std::size_t>(asset->Asset()->len)), candidate == zone.get()};
                }
                return std::nullopt;
            };
            const ScriptSourceLookup destinationLookup = [&destinationStock, &namespaceZones](const std::string& path) -> std::optional<ScriptSource>
            {
                if (const auto file = destinationStock.ReadResource(path))
                    return ScriptSource{std::string(file->begin(), file->end()), false};
                for (const auto* candidate : namespaceZones)
                {
                    const auto* asset = candidate->m_pools.GetAsset<IW4::AssetRawFile>(path);
                    if (!asset || asset->IsReference())
                        continue;
                    if (auto text = Iw4RawFileText(*asset->Asset()))
                        return ScriptSource{std::move(*text), false};
                }
                return std::nullopt;
            };

            const auto graph = DiagnoseScriptGraph(root, lookup);
            std::string closureList;
            for (const auto& path : graph.m_scripts)
                closureList += path + " ";
            std::cout << std::format("SCRIPTGRAPH\t{}\tscripts={} mapZone={} functions={} multiplayerFunctions={} issues={}\t{}\n",
                                     map,
                                     graph.m_scripts.size(),
                                     graph.m_map_zone_scripts.size(),
                                     graph.m_functions,
                                     graph.m_multiplayer_functions,
                                     graph.m_issues.size(),
                                     closureList);
            PrintIssues("graph", map, graph.m_issues);

            std::vector<porting::iw3_iw4::MapEntity> entities;
            const auto* mapEnts = zone->m_pools.GetAsset<IW3::AssetMapEnts>(std::format("maps/mp/{}.d3dbsp", map));
            if (mapEnts && !mapEnts->IsReference())
            {
                auto parsed =
                    ParseEntityString(std::string_view(mapEnts->Asset()->entityString, static_cast<std::size_t>(mapEnts->Asset()->numEntityChars - 1)));
                REQUIRE(parsed);
                entities = std::move(*parsed);
            }

            std::map<std::string, unsigned> destructibleTypes;
            for (const auto& entity : entities)
            {
                const auto* targetname = entity.Last("targetname");
                if (!targetname || *targetname != "destructible")
                    continue;
                const auto* type = entity.Last("destructible_type");
                destructibleTypes[std::format("{}/{}", entity.Classname(), type ? *type : std::string("-"))]++;
            }
            std::cout << std::format("SCRIPTDESTRUCTIBLES\t{}\t{}\n", map, Join(destructibleTypes, 100u));

            ScriptTranslationInput input;
            input.m_root_path = root;
            input.m_lookup = lookup;
            input.m_destination = destinationLookup;
            input.m_source_map = map;
            input.m_soldier_types = SoldierTypes(scope, map);
            input.m_entities = mapEnts ? &entities : nullptr;
            const auto plan = PlanScriptTranslation(input);
            std::string units;
            for (const auto& unit : plan.m_units)
                units += unit.m_path + " ";
            std::cout << std::format("SCRIPTPLAN\t{}\tunits={} builtinCalls={}/{} sharedCalls={}/{} references={}/{} issues={} soldierTypes={}/{}\t{}\n",
                                     map,
                                     plan.m_units.size(),
                                     plan.m_supported_builtin_calls,
                                     plan.m_builtin_calls,
                                     plan.m_supported_shared_calls,
                                     plan.m_shared_calls,
                                     plan.m_rewritable_references,
                                     plan.m_references,
                                     plan.m_issues.size(),
                                     input.m_soldier_types ? input.m_soldier_types->first : "-",
                                     input.m_soldier_types ? input.m_soldier_types->second : "-",
                                     units);
            const auto created = std::ranges::count_if(plan.m_destructible_types, &porting::iw3_iw4::DestructibleType::m_created);
            std::set<std::pair<porting::iw3_iw4::ScriptAssetKind, std::string>> destructibleReferences;
            for (const auto& reference : porting::iw3_iw4::DestructibleReferences(plan.m_destructible_types))
                destructibleReferences.emplace(reference.m_kind, reference.m_name);
            std::cout << std::format("SCRIPTSERVICE\t{}\tdestructibles={} entities={} types={}/{} references={}\n",
                                     map,
                                     plan.m_iw3_destructibles ? "service" : "-",
                                     plan.m_destructible_entities,
                                     created,
                                     plan.m_destructible_types.size(),
                                     destructibleReferences.size());
            for (const auto& [kind, name] : destructibleReferences)
            {
                porting_test::Destination destination(GameId::IW4, map + "_reference");
                porting::AssetPorter porter(porting::SourceScope(*zone, std::vector<const Zone*>(scope.begin() + 1, scope.end()), sourceResources.get()),
                                            destination.m_context,
                                            destinationStock);
                std::optional<std::string> error;
                if (kind == porting::iw3_iw4::ScriptAssetKind::XMODEL)
                {
                    if (auto result = porter.Port<IW3::AssetXModel>(name); !result)
                        error = result.error();
                }
                else if (kind == porting::iw3_iw4::ScriptAssetKind::FX)
                {
                    if (auto result = porter.PortPrivate<IW3::AssetFx>({name}); !result)
                        error = result.error();
                }
                else if (auto result = porter.PortPrivate<IW3::AssetSound>({name}); !result)
                    error = result.error();
                std::cout << std::format(
                    "SCRIPTSERVICEREF\t{}\t{}\t{}\t{}\n", map, porting::iw3_iw4::ScriptAssetKindName(kind), name, error ? *error : std::string("ported"));
            }
            std::set<std::string> effectReferences;
            for (const auto& unit : plan.m_units)
            {
                for (const auto& reference : unit.m_analysis.m_references)
                {
                    if (reference.m_kind == porting::iw3_iw4::ScriptAssetKind::FX && reference.m_name)
                        effectReferences.emplace(XAssetInfoGeneric::NormalizeAssetName(*reference.m_name));
                }
            }
            for (const auto& name : effectReferences)
            {
                std::string results[2];
                for (auto mode = 0u; mode != 2u; ++mode)
                {
                    porting_test::Destination destination(GameId::IW4, map + "_effect");
                    porting::AssetPorter porter(porting::SourceScope(*zone, std::vector<const Zone*>(scope.begin() + 1, scope.end()), sourceResources.get()),
                                                destination.m_context,
                                                destinationStock);
                    if (mode == 0u)
                    {
                        auto result = porter.Port<IW3::AssetFx>(name);
                        results[mode] = result ? std::string("ported") : result.error();
                    }
                    else
                    {
                        auto result = porter.PortPrivate<IW3::AssetFx>({name});
                        results[mode] = result ? std::string("ported") : result.error();
                    }
                }
                std::cout << std::format("SCRIPTREF\t{}\tfx\t{}\t{}\t{}\n", map, name, results[0], results[1]);
            }
            std::string unestablished;
            for (const auto& name : plan.m_unestablished_builtins)
                unestablished += name + ", ";
            std::cout << std::format("SCRIPTSHAREDBUILTINS\t{}\t{}\n", map, unestablished);
            PrintIssues("plan", map, plan.m_issues);
            PrintIssues("excluded", map, plan.m_excluded_developer);
            PrintIssues("unreached", map, plan.m_unreached);
            PrintIssues("removed", map, plan.m_removed_unreached);
        }

        std::deque<std::string> pending;
        std::set<std::string> mapScripts;
        for (const auto* asset : zone->m_pools.PoolAssets<IW3::AssetRawFile>())
        {
            if (!asset->IsReference() && asset->m_name.ends_with(".gsc"))
            {
                mapScripts.emplace(asset->m_name);
                pending.emplace_back(asset->m_name);
            }
        }

        std::map<std::string, ScriptAnalysis> closure;
        std::map<std::string, unsigned> missingFiles, parseFailures;
        while (!pending.empty())
        {
            const auto path = pending.front();
            pending.pop_front();
            if (closure.contains(path))
                continue;
            const auto* script = FindScript(scope, path);
            if (!script)
            {
                missingFiles[path]++;
                continue;
            }
            auto analysis = AnalyzeScript(std::string_view(script->buffer, static_cast<std::size_t>(script->len)));
            if (!analysis)
            {
                parseFailures[path + " " + analysis.error()]++;
                continue;
            }
            for (const auto& file : analysis->m_files)
                pending.emplace_back(ScriptPathOf(file.m_path));
            closure.emplace(path, std::move(*analysis));
        }

        std::set<std::string> defined;
        for (const auto& [path, analysis] : closure)
        {
            for (const auto& function : analysis.m_functions)
                defined.emplace(function);
        }

        for (const auto subset : {std::string("map"), std::string("closure")})
        {
            std::map<std::string, unsigned> literal, computed, unresolved, stockShadowed, missingApi, unknownCalls, stockScripts, computedSites;
            auto scripts = 0u, otherStrings = 0u, lines = 0u;
            for (const auto& [path, analysis] : closure)
            {
                if (subset == "map" && !mapScripts.contains(path))
                    continue;
                scripts++;
                otherStrings += static_cast<unsigned>(analysis.m_other_strings.size());
                lines += analysis.m_tokens.empty() ? 0u : analysis.m_tokens.back().m_line;
                if (HoldsAsset(stockZones, IW4::ASSET_TYPE_RAWFILE, path))
                    stockScripts[path]++;
                for (const auto& reference : analysis.m_references)
                {
                    const auto kind = std::string(ScriptAssetKindName(reference.m_kind));
                    if (!reference.m_name)
                    {
                        computed[kind]++;
                        computedSites[std::format("{}:{}:{}", path, reference.m_line, reference.m_function)]++;
                        continue;
                    }
                    literal[kind]++;
                    const auto type3 = Iw3TypeOf(reference.m_kind);
                    const auto type4 = Iw4TypeOf(reference.m_kind);
                    if (type3 && !HoldsAsset(scope, *type3, *reference.m_name))
                        unresolved[kind + " " + *reference.m_name]++;
                    if (type4 && HoldsAsset(stockZones, *type4, *reference.m_name))
                        stockShadowed[kind]++;
                }
                for (const auto& call : analysis.m_calls)
                {
                    if (defined.contains(call.m_name) && subset == "closure")
                        continue;
                    const auto iw3 = IsIw3Function(call.m_name) || IsIw3Method(call.m_name);
                    const auto iw4 = call.m_method ? IsIw4Method(call.m_name) : IsIw4Function(call.m_name);
                    if (iw3 && !iw4)
                        missingApi[std::format("{}{}", call.m_method ? "method " : "", call.m_name)]++;
                    else if (!iw3 && !defined.contains(call.m_name))
                        unknownCalls[call.m_name]++;
                }
            }

            std::cout << std::format("SCRIPTS\t{}\t{}\tscripts={} lines={} literal={} computed={} unresolved={} iw4Shadowed={} otherStrings={}\n",
                                     map,
                                     subset,
                                     scripts,
                                     lines,
                                     Join(literal),
                                     Join(computed),
                                     Join(unresolved),
                                     Join(stockShadowed),
                                     otherStrings);
            std::cout << std::format("SCRIPTAPI\t{}\t{}\tmissingInIw4={}\tunknownCalls={}\n", map, subset, Join(missingApi), Join(unknownCalls));
            std::cout << std::format("SCRIPTFILES\t{}\t{}\tiw4StockScripts={}\tmissing={}\tparseFailures={}\n",
                                     map,
                                     subset,
                                     Join(stockScripts, 200u),
                                     Join(missingFiles),
                                     Join(parseFailures));
            std::cout << std::format("SCRIPTCOMPUTED\t{}\t{}\t{}\n", map, subset, Join(computedSites, 200u));
        }
    }
}
