#include "Game/IW3/IW3.h"
#include "Game/IW4/IW4.h"
#include "Porting/AssetPorter.h"
#include "PortingTestUtils.h"
#include "SearchPath/ISearchPath.h"
#include "StockTestUtils.h"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <fstream>
#include <iostream>
#include <memory>
#include <set>
#include <sstream>
#include <string>
#include <tuple>
#include <vector>

using namespace porting_test;
using namespace stock_test;

namespace
{
    std::vector<std::string> SplitList(const char* text)
    {
        std::vector<std::string> values;
        if (!text)
            return values;
        std::stringstream stream(text);
        std::string value;
        while (std::getline(stream, value, ','))
        {
            if (!value.empty())
                values.emplace_back(value);
        }
        return values;
    }

    void SurveyMapDependencies(const GameId sourceGame,
                               const GameId destinationGame,
                               const char* sourceVariable,
                               const char* destinationVariable,
                               const std::string& mapName,
                               const std::vector<std::string>& extraStockZones)
    {
        const auto* sourceRoot = std::getenv(sourceVariable);
        const auto* destinationRoot = std::getenv(destinationVariable);
        if (!sourceRoot || !destinationRoot)
            SKIP(std::format("{} and {} must be set", sourceVariable, destinationVariable));

        const fs::path sourceZoneDirectory = fs::path(sourceRoot) / "zone" / "english";
        const fs::path destinationZoneDirectory = fs::path(destinationRoot) / "zone" / "english";
        const auto resources = LoadResources(fs::path(sourceRoot) / "main");

        std::vector<std::unique_ptr<Zone>> stock;
        std::vector<const Zone*> stockZones;
        auto stockNames = std::vector<std::string>{"code_post_gfx", "code_post_gfx_mp", "common_mp", "localized_common_mp", "localized_code_post_gfx_mp"};
        stockNames.insert(stockNames.end(), extraStockZones.begin(), extraStockZones.end());
        for (const auto& name : SplitList(std::getenv("OAT_SURVEY_EXTRA_STOCK")))
            stockNames.emplace_back(name);
        for (const auto& name : stockNames)
        {
            stock.emplace_back(LoadStockZone(destinationZoneDirectory, name));
            stockZones.emplace_back(stock.back().get());
        }
        const auto destinationResources = LoadResources(fs::path(destinationRoot) / "main");
        const porting::DestinationStock destinationStock(stockZones, destinationResources.get());

        std::vector<std::unique_ptr<Zone>> dependencyZones;
        std::vector<const Zone*> dependencies;
        const auto dependencyNames = DependencyZones(mapName);
        for (const auto& name : dependencyNames)
        {
            dependencyZones.emplace_back(LoadStockZone(sourceZoneDirectory, name));
            dependencies.emplace_back(dependencyZones.back().get());
        }
        const auto source = LoadStockZone(sourceZoneDirectory, mapName);
        const porting::SourceScope scope(*source, dependencies, resources.get());
        const auto* game = IGame::GetGameById(sourceGame);

        if (const auto* listPath = std::getenv("OAT_COMBINED_LIST"))
        {
            std::ifstream list(listPath);
            REQUIRE(list.is_open());
            std::set<std::pair<std::string, std::string>> wanted;
            std::string typeName;
            std::string name;
            while (std::getline(list, typeName, '\t') && std::getline(list, name))
                wanted.emplace(typeName, name);

            Destination destination(destinationGame, mapName + "_combined", true);
            porting::AssetPorter porter(scope, destination.m_context, destinationStock);
            auto failures = 0u;
            for (const auto* asset : source->m_pools)
            {
                const auto assetTypeName = game->GetAssetTypeName(asset->m_type).value_or("unknown");
                const auto lookupName = asset->IsReference() && asset->m_name.starts_with(',') ? asset->m_name.substr(1) : asset->m_name;
                if (!wanted.contains({assetTypeName, lookupName}))
                    continue;
                if (const auto result = porter.Port(asset->m_type, lookupName); !result)
                {
                    failures++;
                    std::cout << std::format("COMBFAIL\t{}\t{}\t{}\n", assetTypeName, lookupName, result.error());
                }
            }
            std::cout << std::format("COMBINED\t{}\trequested {}\tfailed {}\n", mapName, wanted.size(), failures);
            if (failures != 0u)
                return;
            porter.Complete();

            auto stockCopies = 0u;
            for (const auto* asset : destination.m_zone->m_pools)
            {
                if (asset->IsReference())
                    continue;
                auto named = false;
                auto same = false;
                for (const auto* zone : stockZones)
                {
                    const auto* stockAsset = zone->m_pools.GetAssetOrAssetReference(asset->m_type, asset->m_name);
                    if (!stockAsset || stockAsset->IsReference())
                        continue;
                    named = true;
                    same = same || stockAsset->m_ptr == asset->m_ptr;
                }
                if (same)
                    stockCopies++;
                else if (named)
                    std::cout << std::format("CONVERTEDCOLLIDE\t{}\n", asset->m_name);
            }
            std::cout << std::format("STOCKCOPIES\t{}\t{}\n", mapName, stockCopies);

            const auto loaded = WriteAndLoad(destination);
            const auto* destinationGameInfo = IGame::GetGameById(destinationGame);
            auto assetCount = 0u;
            auto privateCount = 0u;
            auto namespaceCollisions = 0u;
            for (const auto* asset : loaded->m_pools)
            {
                if (asset->IsReference())
                    continue;
                assetCount++;
                if (asset->m_name.contains("porting_"))
                    privateCount++;
                for (const auto* zone : stockZones)
                {
                    if (const auto* stockAsset = zone->m_pools.GetAssetOrAssetReference(asset->m_type, asset->m_name); stockAsset && !stockAsset->IsReference())
                    {
                        namespaceCollisions++;
                        std::cout << std::format(
                            "COLLIDE\t{}\t{}\t{}\n", destinationGameInfo->GetAssetTypeName(asset->m_type).value_or("unknown"), asset->m_name, zone->m_name);
                    }
                }
            }

            auto files = 0u;
            auto replaced = 0u;
            auto privateFiles = 0u;
            if (const auto* written = destination.m_out.GetMockedFile(destination.m_zone->m_name + ".iwd"))
            {
                const auto iwd = LoadWrittenIwd(destination);
                std::vector<std::string> paths;
                iwd->Find(SearchPathSearchOptions().IncludeSubdirectories(true),
                          [&paths](const std::string& path)
                          {
                              paths.emplace_back(path);
                          });
                for (const auto& path : paths)
                {
                    files++;
                    if (path.contains("porting_"))
                        privateFiles++;
                    auto writtenFile = iwd->Open(path);
                    std::string writtenData(static_cast<std::size_t>(writtenFile.m_length), '\0');
                    writtenFile.m_stream->read(writtenData.data(), static_cast<std::streamsize>(writtenData.size()));
                    if (const auto stockData = destinationStock.ReadResource(path);
                        stockData && std::string(stockData->begin(), stockData->end()) != writtenData)
                    {
                        replaced++;
                        std::cout << std::format("IWDREPLACE\t{}\n", path);
                    }
                }
            }
            std::cout << std::format("WRITTEN\t{}\tassets {}\tprivate {}\tnamespace collisions {}\tfiles {}\tprivate files {}\treplaced stock files {}\n",
                                     mapName,
                                     assetCount,
                                     privateCount,
                                     namespaceCollisions,
                                     files,
                                     privateFiles,
                                     replaced);
            return;
        }

        std::vector<std::tuple<std::string, std::string, asset_type_t, bool>> assets;
        for (const auto* asset : source->m_pools)
            assets.emplace_back(game->GetAssetTypeName(asset->m_type).value_or("unknown"), asset->m_name, asset->m_type, asset->IsReference());
        std::ranges::sort(assets);

        for (const auto& [typeName, name, type, reference] : assets)
        {
            Destination destination(destinationGame, mapName + "_dependency", true);
            porting::AssetPorter porter(scope, destination.m_context, destinationStock);
            const auto lookupName = reference && name.starts_with(',') ? name.substr(1) : name;
            const auto result = porter.Port(type, lookupName);
            std::string reason;
            if (!result)
            {
                reason = result.error();
                std::ranges::replace(reason, '\n', ' ');
                std::ranges::replace(reason, '\t', ' ');
            }
            std::cout << std::format(
                "DEP\t{}\t{}\t{}\t{}\t{}\t{}\n", mapName, typeName, lookupName, reference ? "reference" : "asset", result ? "OK" : "FAIL", reason);
        }
    }

    template<typename Game_t>
    void SurveyMapEffects(const char* sourceVariable,
                          const char* destinationVariable,
                          const std::string& mapName,
                          const std::vector<std::string>& extraStockZones)
    {
        using FxAsset_t = typename Game_t::AssetFx;
        const auto* sourceRoot = std::getenv(sourceVariable);
        const auto* destinationRoot = std::getenv(destinationVariable);
        if (!sourceRoot || !destinationRoot)
            SKIP(std::format("{} and {} must be set", sourceVariable, destinationVariable));

        const fs::path sourceZoneDirectory = fs::path(sourceRoot) / "zone" / "english";
        const fs::path destinationZoneDirectory = fs::path(destinationRoot) / "zone" / "english";
        std::vector<std::unique_ptr<Zone>> stock;
        auto stockNames = std::vector<std::string>{"code_post_gfx", "code_post_gfx_mp", "common_mp", "localized_common_mp", "localized_code_post_gfx_mp"};
        stockNames.insert(stockNames.end(), extraStockZones.begin(), extraStockZones.end());
        for (const auto& name : stockNames)
            stock.emplace_back(LoadStockZone(destinationZoneDirectory, name));

        std::vector<std::unique_ptr<Zone>> sourceZones;
        for (const auto& name : DependencyZones(mapName))
            sourceZones.emplace_back(LoadStockZone(sourceZoneDirectory, name));
        sourceZones.emplace_back(LoadStockZone(sourceZoneDirectory, mapName));
        const auto& map = *sourceZones.back();

        const auto inNamespace = [&stock](const asset_type_t type, const std::string& name)
        {
            for (const auto& zone : stock)
            {
                if (const auto* asset = zone->m_pools.GetAssetOrAssetReference(type, name); asset && !asset->IsReference())
                    return zone->m_name;
            }
            return std::string();
        };
        const auto inSource = [&sourceZones](const asset_type_t type, const std::string& name) -> const XAssetInfoGeneric*
        {
            for (auto i = sourceZones.size(); i-- > 0u;)
            {
                if (const auto* asset = sourceZones[i]->m_pools.GetAssetOrAssetReference(type, name); asset && !asset->IsReference())
                    return asset;
            }
            return static_cast<const XAssetInfoGeneric*>(nullptr);
        };

        for (const auto* asset : map.m_pools)
        {
            if (asset->m_type != FxAsset_t::EnumEntry)
                continue;
            const auto name = asset->IsReference() && asset->m_name.starts_with(',') ? asset->m_name.substr(1) : asset->m_name;
            const auto* resolved = inSource(FxAsset_t::EnumEntry, name);
            if (!resolved)
            {
                std::cout << std::format("FXMISSING\t{}\t{}\n", mapName, name);
                continue;
            }
            std::cout << std::format("FX\t{}\t{}\t{}\t{}\n", mapName, name, resolved->m_zone->m_name, inNamespace(Game_t::DESTINATION_FX, name));
            const auto& effect = *static_cast<const typename Game_t::FxEffectDef*>(resolved->m_ptr);
            const auto count = effect.elemDefCountLooping + effect.elemDefCountOneShot + effect.elemDefCountEmission;
            for (auto e = 0; e < count; e++)
            {
                const auto& elem = effect.elemDefs[e];
                const auto type = static_cast<int>(elem.elemType);
                std::cout << std::format("FXELEM\t{}\t{}\t{}\n", mapName, name, type);
                for (const auto* ref : {&elem.effectOnImpact, &elem.effectOnDeath, &elem.effectEmitted})
                {
                    if (ref->name)
                        std::cout << std::format("FXREF\t{}\t{}\t{}\t{}\n", mapName, name, ref->name, inNamespace(Game_t::DESTINATION_FX, ref->name));
                }
                if (elem.visualCount == 0)
                    continue;
                const auto material = [&](const typename Game_t::Material* value)
                {
                    if (!value)
                        return;
                    std::string materialName = value->info.name;
                    if (materialName.starts_with(','))
                        materialName = materialName.substr(1);
                    if (const auto* full = inSource(Game_t::AssetMaterial::EnumEntry, materialName))
                        value = static_cast<const typename Game_t::Material*>(full->m_ptr);
                    std::cout << std::format("FXMATERIAL\t{}\t{}\t{}\t{}\t{}\n",
                                             mapName,
                                             name,
                                             materialName,
                                             value->techniqueSet && value->techniqueSet->name ? value->techniqueSet->name : "",
                                             inNamespace(Game_t::DESTINATION_MATERIAL, materialName));
                };
                if (type == Game_t::FX_ELEM_TYPE_DECAL)
                {
                    for (auto v = 0; v < elem.visualCount; v++)
                        for (const auto* value : elem.visuals.markArray[v].materials)
                            material(value);
                    continue;
                }
                for (auto v = 0; v < elem.visualCount; v++)
                {
                    const auto& visual = elem.visualCount > 1 ? elem.visuals.array[v] : elem.visuals.instance;
                    if (type == Game_t::FX_ELEM_TYPE_MODEL && visual.model)
                        std::cout << std::format(
                            "FXMODEL\t{}\t{}\t{}\t{}\n", mapName, name, visual.model->name, inNamespace(Game_t::DESTINATION_XMODEL, visual.model->name));
                    else if (type == Game_t::FX_ELEM_TYPE_RUNNER && visual.effectDef.name)
                        std::cout << std::format(
                            "FXREF\t{}\t{}\t{}\t{}\n", mapName, name, visual.effectDef.name, inNamespace(Game_t::DESTINATION_FX, visual.effectDef.name));
                    else if (type == Game_t::FX_ELEM_TYPE_SOUND && visual.soundName)
                        std::cout << std::format("FXSOUND\t{}\t{}\t{}\t{}\t{}\n",
                                                 mapName,
                                                 name,
                                                 visual.soundName,
                                                 inSource(Game_t::AssetSound::EnumEntry, visual.soundName) ? "source" : "",
                                                 inNamespace(Game_t::DESTINATION_SOUND, visual.soundName));
                    else if (type <= Game_t::FX_ELEM_TYPE_LAST_SPRITE_LIKE && type != Game_t::FX_ELEM_TYPE_MODEL)
                        material(visual.material);
                }
            }
        }
    }

    TEST_CASE("Stock IW3 map dependencies port to IW4", "[.stock][porting][iw3][iw4][dependencies]")
    {
        const auto* map = std::getenv("OAT_DEPENDENCY_MAP");
        SurveyMapDependencies(GameId::IW3, GameId::IW4, "OAT_IW3_PATH", "OAT_IW4_PATH", map ? map : "mp_citystreets", {"mp_brecourt"});
    }

    TEST_CASE("Stock IW4 map dependencies port to IW3", "[.stock][porting][iw4][iw3][dependencies]")
    {
        const auto* map = std::getenv("OAT_DEPENDENCY_MAP");
        SurveyMapDependencies(GameId::IW4, GameId::IW3, "OAT_IW4_PATH", "OAT_IW3_PATH", map ? map : "mp_brecourt", {"mp_overgrown", "mp_showdown"});
    }

    struct IW3Effects
    {
        using AssetFx = IW3::AssetFx;
        static constexpr asset_type_t DESTINATION_FX = IW4::ASSET_TYPE_FX;
        static constexpr asset_type_t DESTINATION_MATERIAL = IW4::ASSET_TYPE_MATERIAL;
        static constexpr asset_type_t DESTINATION_XMODEL = IW4::ASSET_TYPE_XMODEL;
        static constexpr asset_type_t DESTINATION_SOUND = IW4::ASSET_TYPE_SOUND;
        using AssetMaterial = IW3::AssetMaterial;
        using AssetXModel = IW3::AssetXModel;
        using AssetSound = IW3::AssetSound;
        using FxEffectDef = IW3::FxEffectDef;
        using Material = IW3::Material;
        static constexpr int FX_ELEM_TYPE_DECAL = IW3::FX_ELEM_TYPE_DECAL;
        static constexpr int FX_ELEM_TYPE_MODEL = IW3::FX_ELEM_TYPE_MODEL;
        static constexpr int FX_ELEM_TYPE_RUNNER = IW3::FX_ELEM_TYPE_RUNNER;
        static constexpr int FX_ELEM_TYPE_SOUND = IW3::FX_ELEM_TYPE_SOUND;
        static constexpr int FX_ELEM_TYPE_LAST_SPRITE_LIKE = IW3::FX_ELEM_TYPE_CLOUD;
    };

    struct IW4Effects
    {
        using AssetFx = IW4::AssetFx;
        static constexpr asset_type_t DESTINATION_FX = IW3::ASSET_TYPE_FX;
        static constexpr asset_type_t DESTINATION_MATERIAL = IW3::ASSET_TYPE_MATERIAL;
        static constexpr asset_type_t DESTINATION_XMODEL = IW3::ASSET_TYPE_XMODEL;
        static constexpr asset_type_t DESTINATION_SOUND = IW3::ASSET_TYPE_SOUND;
        using AssetMaterial = IW4::AssetMaterial;
        using AssetXModel = IW4::AssetXModel;
        using AssetSound = IW4::AssetSound;
        using FxEffectDef = IW4::FxEffectDef;
        using Material = IW4::Material;
        static constexpr int FX_ELEM_TYPE_DECAL = IW4::FX_ELEM_TYPE_DECAL;
        static constexpr int FX_ELEM_TYPE_MODEL = IW4::FX_ELEM_TYPE_MODEL;
        static constexpr int FX_ELEM_TYPE_RUNNER = IW4::FX_ELEM_TYPE_RUNNER;
        static constexpr int FX_ELEM_TYPE_SOUND = IW4::FX_ELEM_TYPE_SOUND;
        static constexpr int FX_ELEM_TYPE_LAST_SPRITE_LIKE = IW4::FX_ELEM_TYPE_SPARK_FOUNTAIN;
    };

    TEST_CASE("Stock IW3 map effects", "[.stock][porting][iw3][iw4][fx][survey]")
    {

        SurveyMapEffects<IW3Effects>("OAT_IW3_PATH", "OAT_IW4_PATH", "mp_citystreets", {"mp_brecourt", "mp_afghan"});
    }

    TEST_CASE("Stock IW4 map effects", "[.stock][porting][iw4][iw3][fx][survey]")
    {

        SurveyMapEffects<IW4Effects>("OAT_IW4_PATH", "OAT_IW3_PATH", "mp_brecourt", {"mp_overgrown", "mp_showdown"});
    }
} // namespace
