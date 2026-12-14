#include "Game/IW3/IW3.h"
#include "Game/IW3IW4/ImpactTableTransfer.h"
#include "Game/IW4/IW4.h"
#include "Porting/AssetPorter.h"
#include "PortingTestUtils.h"
#include "StockTestUtils.h"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <iostream>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace fs = std::filesystem;
using namespace porting_test;
using namespace stock_test;

namespace
{
    const std::vector<std::string> IW3_IMPACT_ZONES{"ac130",         "bog_a",        "bog_b",          "cargoship", "code_post_gfx", "code_post_gfx_mp",
                                                    "common",        "common_mp",    "mp_backlot",     "mp_bloc",   "mp_bog",        "mp_broadcast",
                                                    "mp_carentan",   "mp_cargoship", "mp_citystreets", "mp_convoy", "mp_countdown",  "mp_crash",
                                                    "mp_crash_snow", "mp_creek",     "mp_crossfire",   "mp_farm",   "mp_killhouse",  "mp_overgrown",
                                                    "mp_pipeline",   "mp_shipment",  "mp_showdown",    "mp_strike", "mp_vacant"};
    const std::vector<std::string> IW4_IMPACT_ZONES{"af_chase",
                                                    "cliffhanger",
                                                    "code_post_gfx",
                                                    "code_post_gfx_mp",
                                                    "common",
                                                    "common_mp",
                                                    "dcburning",
                                                    "ending",
                                                    "mp_afghan",
                                                    "mp_boneyard",
                                                    "mp_brecourt",
                                                    "mp_checkpoint",
                                                    "mp_derail",
                                                    "mp_estate",
                                                    "mp_favela",
                                                    "mp_highrise",
                                                    "mp_invasion",
                                                    "mp_nightshift",
                                                    "mp_quarry",
                                                    "mp_rundown",
                                                    "mp_rust",
                                                    "mp_subbase",
                                                    "mp_terminal",
                                                    "mp_underpass",
                                                    "so_chopper_invasion",
                                                    "so_crossing_so_bridge",
                                                    "so_demo_so_bridge"};

    std::string OneLine(std::string text)
    {
        std::ranges::replace(text, '\t', ' ');
        std::ranges::replace(text, '\n', ' ');
        return text;
    }

    template<typename Direction_t>
    void SurveyImpactTables(const GameId destinationGame,
                            const char* sourceVariable,
                            const char* destinationVariable,
                            const std::vector<std::string>& sourceZones,
                            const std::vector<std::string>& namespaceZones)
    {
        using SourceImpact_t = typename Direction_t::SourceImpact_t;
        using SourceFx_t = typename Direction_t::SourceFx_t;
        using DestinationImpact_t = typename Direction_t::DestinationImpact_t;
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
        const auto rules = ComparisonStock(stockPointers);
        const porting::DestinationStock isolated(stockPointers, destinationResources.get());
        const auto* stockTable = isolated.Find(DestinationImpact_t::EnumEntry, "");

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
            for (const auto* table : source->m_pools.template PoolAssets<SourceImpact_t>())
            {
                if (table->IsReference())
                    continue;

                for (const std::string mode : {"rules", "namespace", "private"})
                {
                    Destination alone(destinationGame, zoneName + "_impact");
                    porting::AssetPorter porter(scope, alone.m_context, mode == "rules" ? rules : isolated);
                    std::string error;
                    std::string destinationName = table->m_name;
                    if (mode == "private")
                    {
                        if (const auto mapping = porter.template PortPrivate<SourceImpact_t>({table->m_name}); !mapping)
                            error = mapping.error();
                        else
                            destinationName = mapping->front().second;
                    }
                    else if (const auto result = porter.Port(SourceImpact_t::EnumEntry, table->m_name); !result)
                        error = result.error();
                    if (error.empty())
                        porter.Complete();
                    std::cout << std::format("IMPACT\t{}\t{}\t{}\t{}\t{}\n", zoneName, table->m_name, mode, error.empty() ? "OK" : "FAIL", OneLine(error));

                    if (mode != "private" || !error.empty() || !stockTable)
                        continue;
                    const auto* converted = alone.m_zone->m_pools.GetAssetOrAssetReference(DestinationImpact_t::EnumEntry, destinationName);
                    if (!converted || converted->IsReference())
                        continue;
                    const porting::AssetLookup convertedLookup = [&alone](const asset_type_t type, const std::string& name) -> const XAssetInfoGeneric*
                    {
                        return alone.m_zone->m_pools.GetAssetOrAssetReference(type, name);
                    };
                    const porting::AssetLookup stockLookup = [&isolated](const asset_type_t type, const std::string& name)
                    {
                        return isolated.Find(type, name);
                    };
                    for (const auto& cell :
                         porting::iw3_iw4::CompareImpactCells<Direction_t>(*static_cast<const typename Direction_t::DestinationTable_t*>(converted->m_ptr),
                                                                           convertedLookup,
                                                                           *static_cast<const typename Direction_t::DestinationTable_t*>(stockTable->m_ptr),
                                                                           stockLookup))
                    {
                        static constexpr const char* VERDICTS[]{"same", "different", "inconclusive"};
                        std::cout << std::format("IMPACTCELL\t{}\t{}\t{}\t{}\t{}\t{}\n",
                                                 zoneName,
                                                 table->m_name,
                                                 Direction_t::DestinationRowName(cell.m_row),
                                                 porting::iw3_iw4::ImpactColumnName(cell.m_column),
                                                 VERDICTS[static_cast<int>(cell.m_verdict)],
                                                 OneLine(cell.m_reason));
                    }
                }

                struct EffectResult
                {
                    std::unique_ptr<Destination> m_destination;
                    std::string m_error;
                    std::string m_name;
                };

                std::map<std::string, EffectResult> effectResults;
                const porting::AssetLookup stockLookup = [&isolated](const asset_type_t type, const std::string& name)
                {
                    return isolated.Find(type, name);
                };
                const auto& sourceTable = *static_cast<const typename Direction_t::SourceTable_t*>(table->m_ptr);
                for (auto row = 0uz; row < Direction_t::SOURCE_ROWS && sourceTable.table; row++)
                {
                    for (auto column = 0uz; column < porting::iw3_iw4::ENTRY_COLUMNS<std::remove_cvref_t<decltype(sourceTable.table[0])>>; column++)
                    {
                        const auto* effect = porting::iw3_iw4::ImpactCell(sourceTable.table[row], column);
                        const auto destinationRow = Direction_t::DestinationRow(row);
                        const auto selectable = destinationRow && column < porting::iw3_iw4::IMPACT_COLUMNS;
                        const auto prefix = std::format("IMPACTENTRY\t{}\t{}\t{}\t{}",
                                                        zoneName,
                                                        table->m_name,
                                                        Direction_t::SourceRowName(row),
                                                        porting::iw3_iw4::ImpactColumnName(column));
                        if (!effect || !effect->name)
                        {
                            std::cout << std::format("{}\t\t{}\t\t\n", prefix, selectable ? "NULL" : "DROPPEDNULL");
                            continue;
                        }
                        const auto name = porting::iw3_iw4::StripReferencePrefix(effect->name);
                        if (!selectable)
                        {
                            std::cout << std::format("{}\t{}\tDROPPED\t\t\n", prefix, name);
                            continue;
                        }
                        auto [entry, inserted] = effectResults.try_emplace(name);
                        auto& result = entry->second;
                        if (inserted)
                        {
                            result.m_destination = std::make_unique<Destination>(destinationGame, zoneName + "_impact_fx");
                            porting::AssetPorter porter(scope, result.m_destination->m_context, isolated);
                            const auto mapping = porter.template PortPrivate<SourceFx_t>({name});
                            if (mapping)
                                result.m_name = mapping->front().second;
                            else
                                result.m_error = OneLine(mapping.error());
                        }

                        std::string verdict;
                        if (result.m_error.empty() && stockTable)
                        {
                            const auto& stock = *static_cast<const typename Direction_t::DestinationTable_t*>(stockTable->m_ptr);
                            const auto* stockEffect = stock.table ? porting::iw3_iw4::ImpactCell(stock.table[*destinationRow], column) : nullptr;
                            const auto* converted =
                                result.m_destination->m_zone->m_pools.GetAssetOrAssetReference(Direction_t::DestinationFx_t::EnumEntry, result.m_name);
                            if (!stockEffect || !stockEffect->name)
                                verdict = "different\tthe stock table has no effect there";
                            else if (!converted)
                                verdict = "inconclusive\tthe converted effect is missing";
                            else
                            {
                                const auto stockName = porting::iw3_iw4::StripReferencePrefix(stockEffect->name);
                                const auto* stockInfo = isolated.Find(Direction_t::DestinationFx_t::EnumEntry, stockName);
                                const porting::AssetLookup convertedLookup = [&result](const asset_type_t type,
                                                                                       const std::string& assetName) -> const XAssetInfoGeneric*
                                {
                                    return result.m_destination->m_zone->m_pools.GetAssetOrAssetReference(type, assetName);
                                };
                                if (!stockInfo)
                                    verdict = "inconclusive\tthe stock effect can't be resolved";
                                else if (converted->IsReference())
                                    verdict = XAssetInfoGeneric::NormalizeAssetName(result.m_name) == XAssetInfoGeneric::NormalizeAssetName(stockName)
                                                  ? "same\t"
                                                  : std::format("different\tthe stock table selects \"{}\"", stockName);
                                else if (auto error = porting::iw3_iw4::CompareFxWithStock<typename Direction_t::FxDirection_t>(
                                             *converted, convertedLookup, *stockInfo, stockLookup))
                                    verdict = std::format("{}\t{}",
                                                          error->contains("is not established") || error->contains("is not verified")
                                                                  || error->contains("is only a reference")
                                                              ? "inconclusive"
                                                              : "different",
                                                          OneLine(*error));
                                else
                                    verdict = "same\t";
                            }
                        }
                        std::cout << std::format("{}\t{}\t{}\t{}\t{}\n", prefix, name, result.m_error.empty() ? "OK" : "FAIL", result.m_error, verdict);
                    }
                }
            }
        }
    }

    TEST_CASE("Stock IW3 impact tables survey", "[.stock][porting][iw3][iw4][impactfx][survey]")
    {
        SurveyImpactTables<porting::iw3_iw4::ImpactIw3ToIw4>(
            GameId::IW4,
            "OAT_IW3_PATH",
            "OAT_IW4_PATH",
            IW3_IMPACT_ZONES,
            {"code_post_gfx", "code_post_gfx_mp", "common_mp", "localized_common_mp", "localized_code_post_gfx_mp"});
    }

    TEST_CASE("Stock IW4 impact tables survey", "[.stock][porting][iw4][iw3][impactfx][survey]")
    {
        SurveyImpactTables<porting::iw3_iw4::ImpactIw4ToIw3>(
            GameId::IW3,
            "OAT_IW4_PATH",
            "OAT_IW3_PATH",
            IW4_IMPACT_ZONES,
            {"code_post_gfx", "code_post_gfx_mp", "common_mp", "localized_common_mp", "localized_code_post_gfx_mp"});
    }
} // namespace
