#include "Game/IW3/IW3.h"
#include "Game/IW4/IW4.h"
#include "Porting/AssetPorter.h"
#include "PortingTestUtils.h"
#include "StockTestUtils.h"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <iostream>
#include <map>
#include <memory>
#include <string>
#include <vector>

using namespace stock_test;

namespace
{
    std::vector<std::string> SurveyZoneNames(const fs::path& directory)
    {
        std::vector<std::string> names;
        for (const auto& entry : fs::directory_iterator(directory))
        {
            if (entry.path().extension() == ".ff")
                names.emplace_back(entry.path().stem().string());
        }
        std::ranges::sort(names);

        unsigned index = 0;
        unsigned count = 1;
        if (const auto* shard = std::getenv("OAT_SURVEY_SHARD"); shard && std::sscanf(shard, "%u/%u", &index, &count) == 2 && count > 0)
        {
            std::vector<std::string> mine;
            for (auto i = 0uz; i < names.size(); i++)
            {
                if (i % count == index)
                    mine.emplace_back(names[i]);
            }
            return mine;
        }
        return names;
    }

    class ZoneCache
    {
    public:
        explicit ZoneCache(fs::path directory)
            : m_directory(std::move(directory))
        {
        }

        std::vector<const Zone*> Get(const std::vector<std::string>& names, const std::string& except = {})
        {
            std::vector<const Zone*> zones;
            for (const auto& name : names)
            {
                if (name == except || !fs::exists(m_directory / std::format("{}.ff", name)))
                    continue;
                auto& zone = m_zones[name];
                if (!zone)
                    zone = LoadStockZone(m_directory, name);
                zones.emplace_back(zone.get());
            }
            return zones;
        }

    private:
        fs::path m_directory;
        std::map<std::string, std::unique_ptr<Zone>> m_zones;
    };

    template<typename SourceList_t> unsigned CountRenamedEntries(const Zone& zone)
    {
        auto renamed = 0u;
        for (const auto* asset : zone.m_pools.PoolAssets<SourceList_t>())
        {
            if (asset->IsReference())
                continue;
            const auto& list = *asset->Asset();
            for (auto i = 0; i < list.count; i++)
            {
                const auto* name = list.head[i].aliasName;
                if (!name || !list.aliasName || XAssetInfoGeneric::NormalizeAssetName(name) != XAssetInfoGeneric::NormalizeAssetName(list.aliasName))
                {
                    renamed++;
                    std::cout << std::format("ENTRYNAME\t{}\t{}\t{}\t{}\n", zone.m_name, list.aliasName ? list.aliasName : "", i, name ? name : "-");
                }
            }
        }
        return renamed;
    }

    template<typename SourcePreset_t, typename SourceList_t, typename DestinationPreset_t>
    void SurveyPhysPresets(const GameId destinationGame, const char* sourceVariable, const char* destinationVariable)
    {
        const auto* sourceRoot = std::getenv(sourceVariable);
        const auto* destinationRoot = std::getenv(destinationVariable);
        if (!sourceRoot || !destinationRoot)
            SKIP(std::format("{} and {} must be set", sourceVariable, destinationVariable));

        const auto sourceDirectory = fs::path(sourceRoot) / "zone" / "english";
        ZoneCache sourceZones(sourceDirectory);
        ZoneCache destinationZones(fs::path(destinationRoot) / "zone" / "english");
        const auto sourceResources = LoadResources(fs::path(sourceRoot) / "main");
        const auto destinationResources = LoadResources(fs::path(destinationRoot) / "main");
        const porting::DestinationStock stock(
            destinationZones.Get({"code_post_gfx", "code_post_gfx_mp", "common_mp", "localized_common_mp", "localized_code_post_gfx_mp"}),
            destinationResources.get());

        for (const auto& zoneName : SurveyZoneNames(sourceDirectory))
        {
            const auto zone = LoadStockZone(sourceDirectory, zoneName);
            CountRenamedEntries<SourceList_t>(*zone);
            const auto dependencies = sourceZones.Get(DependencyZones(zoneName), zoneName);
            for (const auto* asset : zone->m_pools.template PoolAssets<SourcePreset_t>())
            {
                if (asset->IsReference())
                    continue;
                const auto& source = *asset->Asset();
                auto perSurface = true;
                if constexpr (requires { source.perSurfaceSndAlias; })
                    perSurface = source.perSurfaceSndAlias;

                porting_test::Destination destination(destinationGame, "PhysPresetSurvey");
                porting::AssetPorter porter(porting::SourceScope(*zone, dependencies, sourceResources.get()), destination.m_context, stock);
                const auto result = porter.Port(*asset);
                std::string reason;
                std::string prefix = "-";
                std::string kind = "-";
                auto destinationPerSurface = false;
                if (result)
                {
                    porter.Complete();
                    const auto& converted = *static_cast<const typename DestinationPreset_t::Type*>((*result)->m_ptr);
                    prefix = converted.sndAliasPrefix;
                    if constexpr (requires { converted.perSurfaceSndAlias; })
                        destinationPerSurface = converted.perSurfaceSndAlias;
                    kind = prefix.empty() ? "empty" : (prefix == source.sndAliasPrefix ? "kept" : "generated");
                }
                else
                {
                    reason = result.error();
                    std::ranges::replace(reason, '\t', ' ');
                    std::ranges::replace(reason, '\n', ' ');
                }

                std::cout << std::format("PHYS\t{}\t{}\t{}\t{}\t{}\t{}\t{}\t{}\t{}\t{}\n",
                                         zoneName,
                                         asset->m_name,
                                         source.sndAliasPrefix ? source.sndAliasPrefix : "(null)",
                                         perSurface ? 1 : 0,
                                         result ? "OK" : "FAIL",
                                         kind,
                                         prefix,
                                         destinationPerSurface ? 1 : 0,
                                         destination.m_zone->m_pools.GetTotalAssetCount(),
                                         reason);
            }
        }
    }

    TEST_CASE("Stock IW3 phys presets port to IW4 with their sounds", "[.stock][porting][iw3][iw4][physpreset][survey]")
    {
        SurveyPhysPresets<IW3::AssetPhysPreset, IW3::AssetSound, IW4::AssetPhysPreset>(GameId::IW4, "OAT_IW3_PATH", "OAT_IW4_PATH");
    }

    TEST_CASE("Stock IW4 phys presets port to IW3 with their sounds", "[.stock][porting][iw4][iw3][physpreset][survey]")
    {
        SurveyPhysPresets<IW4::AssetPhysPreset, IW4::AssetSound, IW3::AssetPhysPreset>(GameId::IW3, "OAT_IW4_PATH", "OAT_IW3_PATH");
    }
} // namespace
