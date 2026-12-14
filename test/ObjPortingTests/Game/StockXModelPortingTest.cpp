#include "Game/IW3/IW3.h"
#include "Game/IW3IW4/Material/Iw4xTechniques.h"
#include "Game/IW3IW4/Material/MaterialLit.h"
#include "Game/IW3IW4/WorldCompatibility.h"
#include "Game/IW4/IW4.h"
#include "MaterialTestUtils.h"
#include "OatTestPaths.h"
#include "Porting/AssetPorter.h"
#include "PortingTestUtils.h"
#include "StockPortingUtils.h"
#include "StockTestUtils.h"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <iostream>
#include <map>
#include <ranges>
#include <regex>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

using namespace porting_test;
using namespace stock_test;

namespace
{
    std::pair<std::string, std::string> Classify(const std::string& error)
    {
        const auto reason = error.substr(error.find("\": ") + 3u);
        if (reason.starts_with("the material "))
        {
            std::smatch match;
            if (std::regex_search(reason, match, std::regex(R"re(its technique set "([^"]+)")re")))
                return {"material", std::format("technique set {}: {}", match[1].str(), Generalize(match.suffix().str()))};
            return {"material", Generalize(reason.substr(reason.find("could not be ported: ")))};
        }

        if (reason.starts_with("its phys preset"))
            return {"physics preset", Generalize(reason)};

        if (reason.find("phys") != std::string::npos)
            return {"physics", std::regex_replace(Generalize(reason), std::regex(R"(\d+)"), "N")};

        return {"geometry", std::regex_replace(Generalize(reason), std::regex(R"(\d+)"), "N")};
    }

    template<typename SourceXModelAsset_t, typename DestinationXModelAsset_t>
    void PortStockModels(const GameId sourceGame,
                         const GameId destinationGame,
                         const char* sourceVariable,
                         const char* destinationVariable,
                         const std::vector<std::string>& sourceZones,
                         const std::vector<std::string>& extraStockZones = {})
    {
        const auto* sourceRoot = std::getenv(sourceVariable);
        const auto* destinationRoot = std::getenv(destinationVariable);
        if (!sourceRoot || !destinationRoot)
            SKIP(std::format("{} and {} must be set", sourceVariable, destinationVariable));

        const fs::path sourceZoneDirectory = fs::path(sourceRoot) / "zone" / "english";
        const fs::path destinationZoneDirectory = fs::path(destinationRoot) / "zone" / "english";
        const auto resources = LoadResources(fs::path(sourceRoot) / "main");

        const auto codePostGfx = LoadStockZone(destinationZoneDirectory, "code_post_gfx");
        const auto codePostGfxMp = LoadStockZone(destinationZoneDirectory, "code_post_gfx_mp");
        const auto commonMp = LoadStockZone(destinationZoneDirectory, "common_mp");
        const auto localizedCommonMp = LoadStockZone(destinationZoneDirectory, "localized_common_mp");
        const auto localizedCodePostGfxMp = LoadStockZone(destinationZoneDirectory, "localized_code_post_gfx_mp");
        std::vector<std::unique_ptr<Zone>> extraStock;
        std::vector<const Zone*> stockZones{codePostGfx.get(), codePostGfxMp.get(), commonMp.get(), localizedCommonMp.get(), localizedCodePostGfxMp.get()};
        for (const auto& name : extraStockZones)
        {
            extraStock.emplace_back(LoadStockZone(destinationZoneDirectory, name));
            stockZones.emplace_back(extraStock.back().get());
        }
        const porting::DestinationStock stock(stockZones);

        auto shardIndex = 0u;
        auto shardCount = 1u;
        if (const auto* shard = std::getenv("OAT_SURVEY_SHARD"))
        {
            const std::string text(shard);
            shardIndex = static_cast<unsigned>(std::stoul(text.substr(0, text.find('/'))));
            shardCount = static_cast<unsigned>(std::stoul(text.substr(text.find('/') + 1u)));
        }

        using SourceMaterialAsset_t = std::conditional_t<std::is_same_v<SourceXModelAsset_t, IW3::AssetXModel>, IW3::AssetMaterial, IW4::AssetMaterial>;

        std::set<std::string> seen;
        auto modelCount = 0u;
        auto portedCount = 0u;
        auto withPhysics = 0u;
        auto portedWithPhysics = 0u;
        std::map<std::string, unsigned> failuresByCategory;
        std::map<std::pair<std::string, std::string>, unsigned> failures;
        std::map<std::pair<std::string, std::string>, std::string> examples;
        std::map<std::string, std::unique_ptr<Zone>> dependencyZones;

        for (auto zoneIndex = 0u; zoneIndex < sourceZones.size(); zoneIndex++)
        {
            if (zoneIndex % shardCount != shardIndex)
                continue;
            const auto& zoneName = sourceZones[zoneIndex];
            if (const auto* only = std::getenv("OAT_SURVEY_ZONES"); only && !std::string(only).contains(zoneName))
                continue;
            CAPTURE(zoneName);
            std::vector<const Zone*> dependencies;
            for (const auto& dependencyName : DependencyZones(zoneName))
            {
                auto& dependency = dependencyZones[dependencyName];
                if (!dependency)
                    dependency = LoadStockZone(sourceZoneDirectory, dependencyName);
                dependencies.emplace_back(dependency.get());
            }

            Destination destination(destinationGame, zoneName + "_models", true);
            std::vector<std::string> ported;
            {
                const auto source = LoadStockZone(sourceZoneDirectory, zoneName);
                const porting::SourceScope scope(*source, dependencies, resources.get());
                auto techsetOf = [&source, &dependencies](const auto& material) -> std::string
                {
                    const auto* resolved = &material;
                    if (!resolved->techniqueSet && material.info.name && material.info.name[0] == ',')
                    {
                        std::vector<const Zone*> zones{source.get()};
                        zones.insert(zones.end(), dependencies.begin(), dependencies.end());
                        for (const auto* zone : zones)
                        {
                            const auto* asset = zone->m_pools.template GetAsset<SourceMaterialAsset_t>(material.info.name + 1);
                            if (asset && !asset->IsReference())
                            {
                                resolved = asset->Asset();
                                break;
                            }
                        }
                    }
                    if (!resolved->techniqueSet || !resolved->techniqueSet->name)
                        return "";
                    const std::string name = resolved->techniqueSet->name;
                    return name.starts_with(',') ? name.substr(1) : name;
                };

                for (const auto* model : source->m_pools.template PoolAssets<SourceXModelAsset_t>())
                {
                    if (model->IsReference() || !seen.emplace(model->m_name).second)
                        continue;

                    modelCount++;
                    const auto& xmodel = *model->Asset();
                    bool physics;
                    if constexpr (std::is_same_v<SourceXModelAsset_t, IW3::AssetXModel>)
                        physics = xmodel.physGeoms != nullptr;
                    else
                        physics = xmodel.physCollmap != nullptr;
                    withPhysics += physics ? 1u : 0u;

                    Destination alone(destinationGame, zoneName + "_alone");
                    porting::AssetPorter porter(scope, alone.m_context, stock);
                    const auto result = porter.template Port<SourceXModelAsset_t>(model->m_name);
                    if (!result)
                    {
                        const auto key = Classify(result.error());
                        failuresByCategory[key.first]++;
                        failures[key]++;
                        examples.try_emplace(key, result.error());

                        std::set<std::string> materialBlockers;
                        for (auto i = 0u; i < xmodel.numsurfs; i++)
                        {
                            const auto* material = xmodel.materialHandles[i];
                            if (!material || !material->info.name)
                                continue;
                            Destination materialAlone(destinationGame, zoneName + "_material");
                            porting::AssetPorter materialPorter(scope, materialAlone.m_context, stock);
                            const auto materialResult = materialPorter.template Port<SourceMaterialAsset_t>(material->info.name);
                            if (materialResult)
                                continue;
                            const auto techset = techsetOf(*material);
                            const auto& error = materialResult.error();
                            materialBlockers.emplace(std::format("{}|{}|{}", material->info.name, techset, Generalize(error.substr(error.find("\": ") + 3u))));
                        }

                        std::string blockers;
                        for (const auto& blocker : materialBlockers)
                            blockers += (blockers.empty() ? "" : "\x1f") + blocker;
                        std::cout << std::format(
                            "SURVEY\t{}\t{}\t{}\t{}\tFAIL\t{}\t{}\t{}\n", zoneIndex, zoneName, model->m_name, physics ? 1 : 0, key.first, key.second, blockers);
                        continue;
                    }

                    std::set<std::string> techsets;
                    for (auto i = 0u; i < xmodel.numsurfs; i++)
                    {
                        if (xmodel.materialHandles[i])
                            techsets.emplace(techsetOf(*xmodel.materialHandles[i]));
                    }
                    std::string used;
                    for (const auto& techset : techsets)
                        used += (used.empty() ? "" : "\x1f") + techset;
                    std::cout << std::format("SURVEY\t{}\t{}\t{}\t{}\tOK\t\t\t{}\n", zoneIndex, zoneName, model->m_name, physics ? 1 : 0, used);
                    portedCount++;
                    portedWithPhysics += physics ? 1u : 0u;
                    ported.emplace_back(model->m_name);
                }

                porting::AssetPorter porter(scope, destination.m_context, stock);
                for (const auto& name : ported)
                {
                    const auto result = porter.template Port<SourceXModelAsset_t>(name);
                    if (!result)
                        FAIL(result.error());
                }
                porter.Complete();
            }

            if (ported.empty())
                continue;

            const auto loadedZone = WriteAndLoad(destination);
            for (const auto& name : ported)
            {
                CAPTURE(name);
                const auto* model = loadedZone->m_pools.template GetAsset<DestinationXModelAsset_t>(name);
                REQUIRE(model);
                CHECK(model->Asset()->numsurfs > 0u);
            }
        }

        std::cout << std::format("{} -> {} models\n", IGame::GetGameById(sourceGame)->GetShortName(), IGame::GetGameById(destinationGame)->GetShortName());
        std::cout << std::format("  {} of {} unique models ported ({} of {} with physics)\n", portedCount, modelCount, portedWithPhysics, withPhysics);
        for (const auto& [category, count] : failuresByCategory)
            std::cout << std::format("  {} blocks {} models\n", category, count);

        std::vector<std::pair<unsigned, std::pair<std::string, std::string>>> sorted;
        for (const auto& [key, count] : failures)
            sorted.emplace_back(count, key);
        std::ranges::sort(sorted, std::greater{});
        for (const auto& [count, key] : sorted)
            std::cout << std::format("    {:5} {}: {}\n          e.g. {}\n", count, key.first, key.second, examples[key]);
    }

    TEST_CASE("Stock IW3 models export to an IW4 mod", "[.ingame][porting][iw3][iw4][xmodel]")
    {
        const auto* sourceRoot = std::getenv("OAT_IW3_PATH");
        const auto* destinationRoot = std::getenv("OAT_IW4_PATH");
        const auto* modDirectory = std::getenv("OAT_INGAME_MOD_DIR");
        const auto* zoneName = std::getenv("OAT_INGAME_ZONE");
        const auto* modelNames = std::getenv("OAT_INGAME_MODELS");
        if (!sourceRoot || !destinationRoot || !modDirectory || !zoneName || !modelNames)
            SKIP("OAT_IW3_PATH, OAT_IW4_PATH, OAT_INGAME_MOD_DIR, OAT_INGAME_ZONE and OAT_INGAME_MODELS must be set");

        const fs::path sourceZoneDirectory = fs::path(sourceRoot) / "zone" / "english";
        const fs::path destinationZoneDirectory = fs::path(destinationRoot) / "zone" / "english";
        const auto resources = LoadResources(fs::path(sourceRoot) / "main");
        const auto codePostGfxMp = LoadStockZone(destinationZoneDirectory, "code_post_gfx_mp");
        const auto commonMp = LoadStockZone(destinationZoneDirectory, "common_mp");
        std::vector<std::unique_ptr<Zone>> extraStock;
        std::vector<const Zone*> stockZones{codePostGfxMp.get(), commonMp.get()};
        if (const auto* extraStockNames = std::getenv("OAT_INGAME_STOCK_ZONES"))
        {
            for (const auto& name : std::views::split(std::string_view(extraStockNames), ','))
                stockZones.emplace_back(extraStock.emplace_back(LoadStockZone(destinationZoneDirectory, std::string(std::string_view(name)))).get());
        }
        std::unique_ptr<Zone> iw4xStock;
        if (std::getenv("OAT_INGAME_IW4X"))
        {
            auto iw4x = porting::iw3_iw4::CreateIw4xStockZone(porting::DestinationStock(stockZones));
            if (!iw4x)
                FAIL(iw4x.error());
            iw4xStock = std::move(*iw4x);
            stockZones.emplace_back(iw4xStock.get());
        }
        auto stock = porting::DestinationStock(stockZones);
        if (iw4xStock)
            stock = stock.WithCapabilities(porting::iw3_iw4::Iw4xRuntimeCapabilities());

        const std::string prefix = std::getenv("OAT_INGAME_PREFIX") ? std::getenv("OAT_INGAME_PREFIX") : "";
        const std::string modelPrefix = std::getenv("OAT_INGAME_KEEP_MODEL_NAMES") ? "" : prefix;

        std::vector<std::pair<std::string, std::string>> entries;
        for (const auto& part : std::views::split(std::string_view(modelNames), ','))
        {
            const std::string entry{std::string_view(part)};
            const auto colon = entry.find(':');
            if (colon == std::string::npos)
                entries.emplace_back(zoneName, entry);
            else
                entries.emplace_back(entry.substr(0, colon), entry.substr(colon + 1u));
        }

        std::vector<std::string> names;
        std::vector<std::string> zones;
        for (const auto& [zone, name] : entries)
        {
            names.emplace_back(name);
            if (std::ranges::find(zones, zone) == zones.end())
                zones.emplace_back(zone);
        }

        std::vector<std::string> animNames;
        if (const auto* anims = std::getenv("OAT_INGAME_ANIMS"))
        {
            for (const auto& name : std::views::split(std::string_view(anims), ','))
                animNames.emplace_back(std::string_view(name));
        }

        Destination destination(GameId::IW4, "mod", true);
        {
            std::vector<std::string> scopeNames;
            for (const auto& zone : zones)
            {
                if (zone != zoneName)
                    scopeNames.emplace_back(zone);
                for (const auto& dependencyName : DependencyZones(zone))
                    scopeNames.emplace_back(dependencyName);
            }

            std::vector<std::unique_ptr<Zone>> scopeZones;
            std::vector<const Zone*> scopePointers;
            for (const auto& name : scopeNames)
            {
                if (name == zoneName
                    || std::ranges::any_of(scopeZones,
                                           [&name](const std::unique_ptr<Zone>& loaded)
                                           {
                                               return loaded->m_name == name;
                                           }))
                    continue;
                scopeZones.emplace_back(LoadStockZone(sourceZoneDirectory, name));
                scopePointers.emplace_back(scopeZones.back().get());
            }

            const auto source = LoadStockZone(sourceZoneDirectory, zoneName);
            if (!prefix.empty())
            {
                std::vector<Zone*> renamed{source.get()};
                for (auto& zone : scopeZones)
                    renamed.emplace_back(zone.get());
                for (auto* zone : renamed)
                {
                    for (auto* asset : zone->m_pools)
                    {
                        if (asset->IsReference()
                            || (asset->m_type != IW3::ASSET_TYPE_MATERIAL && asset->m_type != IW3::ASSET_TYPE_IMAGE
                                && (asset->m_type != IW3::ASSET_TYPE_XMODEL || modelPrefix.empty())))
                            continue;
                        auto& name = asset->m_name;
                        if (name.starts_with('$'))
                            continue;
                        if (name.starts_with("mc/"))
                            name = "mc/" + prefix + name.substr(3);
                        else if (name.starts_with('~'))
                            name = "~" + prefix + name.substr(1);
                        else
                            name = prefix + name;
                    }
                }
            }

            const porting::SourceScope scope(*source, scopePointers, resources.get());
            porting::AssetPorter porter(scope, destination.m_context, stock);
            for (const auto& name : names)
            {
                const auto model = porter.Port<IW3::AssetXModel>(name);
                if (!model)
                    FAIL(model.error());
            }
            for (const auto& name : animNames)
            {
                const auto anim = porter.Port<IW3::AssetXAnim>(name);
                if (!anim)
                    FAIL(anim.error());
            }
            porter.Complete();
        }

        if (const auto* worldName = std::getenv("OAT_INGAME_WORLD_RECORD"))
        {
            const auto recordName = porting::iw3_iw4::WorldCompatibilityRecordName(worldName);
            const auto text = porting::iw3_iw4::WriteWorldCompatibility(porting::iw3_iw4::WorldCompatibility{.m_iw3_reflection_probes = true});
            auto& memory = destination.m_zone->Memory();
            auto* record = memory.Alloc<IW4::RawFile>();
            record->name = memory.Dup(recordName.c_str());
            record->len = static_cast<int>(text.size());
            record->data.buffer = memory.Dup(text.c_str());
            destination.m_zone->m_pools.AddAsset(IW4::ASSET_TYPE_RAWFILE, recordName, record, {}, {}, {});
        }

        const auto loadedZone = WriteAndLoad(destination);
        for (const auto& name : names)
            REQUIRE(loadedZone->m_pools.GetAsset<IW4::AssetXModel>(modelPrefix + name));
        for (const auto& name : animNames)
            REQUIRE(loadedZone->m_pools.GetAsset<IW4::AssetXAnim>(name));

        const auto zonePath = oat::paths::GetTempDirectory("ObjPortingTests") / "mod.ff";
        fs::create_directories(modDirectory);
        fs::copy_file(zonePath, fs::path(modDirectory) / "mod.ff", fs::copy_options::overwrite_existing);
        if (const auto* iwd = destination.m_out.GetMockedFile("mod.iwd"))
        {
            std::ofstream stream(fs::path(modDirectory) / "mod.iwd", std::ios::binary);
            stream.write(reinterpret_cast<const char*>(iwd->m_data.data()), static_cast<std::streamsize>(iwd->m_data.size()));
        }

        for (const auto* asset : loadedZone->m_pools)
            std::cout << std::format("{} {}\n", *IGame::GetGameById(GameId::IW4)->GetAssetTypeName(asset->m_type), asset->m_name);
    }

    TEST_CASE("Stock IW3 assets export to an isolated IW4 mod", "[.ingame][porting][iw3][iw4][namespace]")
    {
        const auto* sourceRoot = std::getenv("OAT_IW3_PATH");
        const auto* destinationRoot = std::getenv("OAT_IW4_PATH");
        const auto* modDirectory = std::getenv("OAT_INGAME_MOD_DIR");
        const auto* zoneName = std::getenv("OAT_INGAME_ZONE");
        const auto* prefixValue = std::getenv("OAT_INGAME_PREFIX");
        if (!sourceRoot || !destinationRoot || !modDirectory || !zoneName || !prefixValue)
            SKIP("OAT_IW3_PATH, OAT_IW4_PATH, OAT_INGAME_MOD_DIR, OAT_INGAME_ZONE and OAT_INGAME_PREFIX must be set");
        const std::string prefix = prefixValue;
        const auto split = [](const char* text)
        {
            std::vector<std::string> values;
            if (text)
            {
                for (const auto& part : std::views::split(std::string_view(text), ','))
                    values.emplace_back(std::string_view(part));
            }
            return values;
        };
        const auto modelNames = split(std::getenv("OAT_INGAME_MODELS"));
        const auto soundNames = split(std::getenv("OAT_INGAME_SOUNDS"));
        const auto effectNames = split(std::getenv("OAT_INGAME_EFFECTS"));
        const auto privateEffectNames = split(std::getenv("OAT_INGAME_PRIVATE_EFFECTS"));

        const fs::path sourceZoneDirectory = fs::path(sourceRoot) / "zone" / "english";
        const fs::path destinationZoneDirectory = fs::path(destinationRoot) / "zone" / "english";
        const auto resources = LoadResources(fs::path(sourceRoot) / "main");
        const auto destinationResources = LoadResources(fs::path(destinationRoot) / "main");
        std::vector<std::unique_ptr<Zone>> stockZones;
        std::vector<const Zone*> stockPointers;
        auto stockNames = std::vector<std::string>{"code_post_gfx_mp", "common_mp", "localized_common_mp"};
        for (const auto& name : split(std::getenv("OAT_INGAME_STOCK_ZONES")))
            stockNames.emplace_back(name);
        for (const auto& name : stockNames)
            stockPointers.emplace_back(stockZones.emplace_back(LoadStockZone(destinationZoneDirectory, name)).get());
        const porting::DestinationStock stock(stockPointers, destinationResources.get());

        std::vector<std::unique_ptr<Zone>> scopeZones;
        std::vector<const Zone*> scopePointers;
        for (const auto& name : DependencyZones(zoneName))
            scopePointers.emplace_back(scopeZones.emplace_back(LoadStockZone(sourceZoneDirectory, name)).get());
        const auto source = LoadStockZone(sourceZoneDirectory, zoneName);

        std::vector<Zone*> renamed{source.get()};
        for (auto& zone : scopeZones)
            renamed.emplace_back(zone.get());
        for (auto* zone : renamed)
        {
            for (auto* asset : zone->m_pools)
            {
                if (asset->IsReference())
                    continue;
                if (asset->m_type == IW3::ASSET_TYPE_XMODEL && std::ranges::find(modelNames, asset->m_name) != modelNames.end())
                    asset->m_name = prefix + asset->m_name;
                else if (asset->m_type == IW3::ASSET_TYPE_SOUND && std::ranges::find(soundNames, asset->m_name) != soundNames.end())
                {
                    asset->m_name = prefix + asset->m_name;
                    auto* list = static_cast<IW3::snd_alias_list_t*>(asset->m_ptr);
                    list->aliasName = zone->Memory().Dup(asset->m_name.c_str());
                    for (auto i = 0; i < list->count; i++)
                        list->head[i].aliasName = list->aliasName;
                }
            }
        }

        Destination destination(GameId::IW4, "mod", true);
        {
            const porting::SourceScope scope(*source, scopePointers, resources.get());
            porting::AssetPorter porter(scope, destination.m_context, stock);
            for (const auto& name : modelNames)
            {
                const auto model = porter.Port<IW3::AssetXModel>(name);
                if (!model)
                    FAIL(model.error());
            }
            for (const auto& name : soundNames)
            {
                const auto sound = porter.Port<IW3::AssetSound>(name);
                if (!sound)
                    FAIL(sound.error());
            }
            for (const auto& name : effectNames)
            {
                const auto effect = porter.Port<IW3::AssetFx>(name);
                if (!effect)
                    FAIL(effect.error());
            }
            if (!privateEffectNames.empty())
            {
                const auto mapping = porter.PortPrivate<IW3::AssetFx>(privateEffectNames);
                if (!mapping)
                    FAIL(mapping.error());
                for (const auto& [sourceName, destinationName] : *mapping)
                    std::cout << std::format("PRIVATEFX {} {}\n", sourceName, destinationName);
            }
            porter.Complete();
        }

        const auto loadedZone = WriteAndLoad(destination);
        const auto zonePath = oat::paths::GetTempDirectory("ObjPortingTests") / "mod.ff";
        fs::create_directories(modDirectory);
        fs::copy_file(zonePath, fs::path(modDirectory) / "mod.ff", fs::copy_options::overwrite_existing);
        if (const auto* iwd = destination.m_out.GetMockedFile("mod.iwd"))
        {
            std::ofstream stream(fs::path(modDirectory) / "mod.iwd", std::ios::binary);
            stream.write(reinterpret_cast<const char*>(iwd->m_data.data()), static_cast<std::streamsize>(iwd->m_data.size()));
        }

        for (const auto* asset : loadedZone->m_pools)
        {
            std::cout << std::format("{} {}\n", *IGame::GetGameById(GameId::IW4)->GetAssetTypeName(asset->m_type), asset->m_name);
            if (asset->m_type == IW4::ASSET_TYPE_SOUND && !asset->IsReference())
            {
                const auto* list = static_cast<const IW4::snd_alias_list_t*>(asset->m_ptr);
                for (auto i = 0; i < list->count; i++)
                {
                    const auto* file = list->head[i].soundFile;
                    if (file && file->type == IW4::SAT_STREAMED)
                        std::cout << std::format("  streamed {}/{}\n", file->u.streamSnd.dir, file->u.streamSnd.name);
                }
            }
            if (asset->m_type == IW4::ASSET_TYPE_MATERIAL && !asset->IsReference())
            {
                const auto* material = static_cast<const IW4::Material*>(asset->m_ptr);
                for (auto i = 0; i < material->textureCount; i++)
                {
                    const auto* image = material->textureTable[i].u.image;
                    if (image && image->name)
                        std::cout << std::format("  image {}\n", image->name);
                }
            }
        }
    }

    TEST_CASE("A stock IW3 model with a detail-mapped camouflage material ports to IW4", "[porting][iw3][iw4][xmodel][detail][stockzones]")
    {
        const auto* sourceRoot = std::getenv("OAT_IW3_PATH");
        const auto* destinationRoot = std::getenv("OAT_IW4_PATH");
        if (!sourceRoot || !destinationRoot)
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        const fs::path sourceZoneDirectory = fs::path(sourceRoot) / "zone" / "english";
        const fs::path destinationZoneDirectory = fs::path(destinationRoot) / "zone" / "english";

        std::vector<std::unique_ptr<Zone>> stockZones;
        std::vector<const Zone*> stockPointers;
        for (const auto* name : {"code_post_gfx_mp", "common_mp", "localized_common_mp", "localized_code_post_gfx_mp"})
            stockPointers.emplace_back(stockZones.emplace_back(LoadStockZone(destinationZoneDirectory, name)).get());
        const porting::DestinationStock stock(stockPointers);

        Destination destination(GameId::IW4, "mod", true);
        {
            const auto resources = LoadResources(fs::path(sourceRoot) / "main");
            std::vector<std::unique_ptr<Zone>> dependencies;
            std::vector<const Zone*> dependencyPointers;
            for (const auto& name : DependencyZones("common_mp"))
                dependencyPointers.emplace_back(dependencies.emplace_back(LoadStockZone(sourceZoneDirectory, name)).get());
            const auto source = LoadStockZone(sourceZoneDirectory, "common_mp");
            const porting::SourceScope scope(*source, dependencyPointers, resources.get());
            porting::AssetPorter porter(scope, destination.m_context, stock);
            const auto model = porter.Port<IW3::AssetXModel>("weapon_ak47_mp_cmdtgr");
            if (!model)
                FAIL(model.error());
            porter.Complete();
        }

        const auto loadedZone = WriteAndLoad(destination);
        const auto* model = loadedZone->m_pools.GetAsset<IW4::AssetXModel>("weapon_ak47_mp_cmdtgr");
        REQUIRE(model);

        const IW4::Material* camouflage = nullptr;
        for (auto i = 0u; i < model->Asset()->numsurfs; i++)
        {
            const auto* material = model->Asset()->materialHandles[i];
            REQUIRE(material);
            if (std::string_view(material->info.name) == "mc/mtl_weapon_ak47_cmdtgr")
                camouflage = material;
        }
        REQUIRE(camouflage);
        REQUIRE(loadedZone->m_pools.GetAsset<IW4::AssetMaterial>("mc/mtl_weapon_ak47_cmdtgr")->Asset() == camouflage);
        REQUIRE(camouflage->techniqueSet);
        CHECK(std::string_view(camouflage->techniqueSet->name) == "mc_l_sm_r0c0d0s0");

        const std::span textures(camouflage->textureTable, camouflage->textureCount);
        const auto detail = std::ranges::find(textures, 0xeb529b4du, &IW4::MaterialTextureDef::nameHash);
        REQUIRE(detail != textures.end());
        CHECK(detail->semantic == 3);
        REQUIRE(detail->u.image);
        CHECK(std::string_view(detail->u.image->name) == "weapon_camo_commando_tiger_red");
        CHECK(loadedZone->m_pools.GetAsset<IW4::AssetImage>("weapon_camo_commando_tiger_red")->Asset() == detail->u.image);

        REQUIRE(camouflage->constantCount == 3);
        CHECK(std::string_view(camouflage->constantTable[0].name, 11) == "detailScale");

        for (const auto& texture : textures)
        {
            REQUIRE(texture.u.image);
            CAPTURE(texture.u.image->name);
            CHECK(loadedZone->m_pools.GetAsset<IW4::AssetImage>(texture.u.image->name));
        }

        const auto* iwd = destination.m_out.GetMockedFile("mod.iwd");
        REQUIRE(iwd);
        const std::string_view iwdBytes(reinterpret_cast<const char*>(iwd->m_data.data()), iwd->m_data.size());
        CHECK(iwdBytes.find("images/weapon_camo_commando_tiger_red.iwi") != std::string_view::npos);
    }

    TEST_CASE("A stock IW3 model with an alpha-tested material ports to IW4", "[porting][iw3][iw4][xmodel][alphatest][stockzones]")
    {
        const auto* sourceRoot = std::getenv("OAT_IW3_PATH");
        const auto* destinationRoot = std::getenv("OAT_IW4_PATH");
        if (!sourceRoot || !destinationRoot)
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        const fs::path sourceZoneDirectory = fs::path(sourceRoot) / "zone" / "english";
        const fs::path destinationZoneDirectory = fs::path(destinationRoot) / "zone" / "english";

        const auto codePostGfxMp = LoadStockZone(destinationZoneDirectory, "code_post_gfx_mp");
        const auto commonMp = LoadStockZone(destinationZoneDirectory, "common_mp");
        const auto brecourt = LoadStockZone(destinationZoneDirectory, "mp_brecourt");
        const porting::DestinationStock stock({codePostGfxMp.get(), commonMp.get(), brecourt.get()});

        Destination destination(GameId::IW4, "mod", true);
        {
            const auto resources = LoadResources(fs::path(sourceRoot) / "main");
            const auto sourceCodePostGfxMp = LoadStockZone(sourceZoneDirectory, "code_post_gfx_mp");
            const auto sourceCommonMp = LoadStockZone(sourceZoneDirectory, "common_mp");
            const auto source = LoadStockZone(sourceZoneDirectory, "mp_shipment");
            const porting::SourceScope scope(*source, {sourceCommonMp.get(), sourceCodePostGfxMp.get()}, resources.get());
            porting::AssetPorter porter(scope, destination.m_context, stock);
            const auto model = porter.Port<IW3::AssetXModel>("com_shopping_cart");
            if (!model)
                FAIL(model.error());
            porter.Complete();
        }

        const auto loadedZone = WriteAndLoad(destination);
        const auto* model = loadedZone->m_pools.GetAsset<IW4::AssetXModel>("com_shopping_cart");
        REQUIRE(model);
        CHECK(model->Asset()->numLods == 4);

        const IW4::Material* cage = nullptr;
        for (auto i = 0u; i < model->Asset()->numsurfs; i++)
        {
            const auto* material = model->Asset()->materialHandles[i];
            REQUIRE(material);
            if (std::string_view(material->info.name) == "mc/mtl_shoppingcartcage")
                cage = material;
        }
        REQUIRE(cage);
        REQUIRE(loadedZone->m_pools.GetAsset<IW4::AssetMaterial>("mc/mtl_shoppingcartcage")->Asset() == cage);
        REQUIRE(cage->techniqueSet);
        CHECK(std::string_view(cage->techniqueSet->name) == "mc_l_sm_t0c0n0s0");
        CHECK(cage->info.gameFlags == 0x90);
        CHECK(cage->info.sortKey == 1);

        const auto* family = porting::iw3_iw4::FindIw4LitFamily(cage->techniqueSet->name);
        REQUIRE(family);
        CHECK(family->m_alpha_test == porting::iw3_iw4::LitAlphaTest::GE128);
        CHECK(!porting::iw3_iw4::CheckLitTechset(*cage->techniqueSet, *family, material_test::ZoneLookup(*loadedZone)));

        const auto states = porting::iw3_iw4::Iw4LitStates(*family, porting::iw3_iw4::LitCull::BACK, porting::iw3_iw4::LitAlphaTest::GE128);
        REQUIRE(cage->stateBitsCount == states.m_bits.size());
        for (auto i = 0u; i < states.m_bits.size(); i++)
        {
            CHECK(cage->stateBitsTable[i].loadBits.raw[0] == states.m_bits[i].first);
            CHECK(cage->stateBitsTable[i].loadBits.raw[1] == states.m_bits[i].second);
        }

        const std::span textures(cage->textureTable, cage->textureCount);
        const auto colorMap = std::ranges::find(textures, 0xa0ab1041u, &IW4::MaterialTextureDef::nameHash);
        REQUIRE(colorMap != textures.end());
        REQUIRE(colorMap->u.image);
        CHECK(std::string_view(colorMap->u.image->name) == "shopping_cart_cage_col#0");
        for (const auto& texture : textures)
        {
            REQUIRE(texture.u.image);
            CAPTURE(texture.u.image->name);
            CHECK(loadedZone->m_pools.GetAsset<IW4::AssetImage>(texture.u.image->name));
        }

        const auto* iwd = destination.m_out.GetMockedFile("mod.iwd");
        REQUIRE(iwd);
        const std::string_view iwdBytes(reinterpret_cast<const char*>(iwd->m_data.data()), iwd->m_data.size());
        CHECK(iwdBytes.find("images/shopping_cart_cage_col#0.iwi") != std::string_view::npos);
    }

    TEST_CASE("A stock IW3 model with blended glass ports to IW4", "[porting][iw3][iw4][xmodel][blend][stockzones]")
    {
        const auto* sourceRoot = std::getenv("OAT_IW3_PATH");
        const auto* destinationRoot = std::getenv("OAT_IW4_PATH");
        if (!sourceRoot || !destinationRoot)
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        const fs::path sourceZoneDirectory = fs::path(sourceRoot) / "zone" / "english";
        const fs::path destinationZoneDirectory = fs::path(destinationRoot) / "zone" / "english";

        const auto codePostGfxMp = LoadStockZone(destinationZoneDirectory, "code_post_gfx_mp");
        const auto commonMp = LoadStockZone(destinationZoneDirectory, "common_mp");
        const auto brecourt = LoadStockZone(destinationZoneDirectory, "mp_brecourt");
        const porting::DestinationStock stock({codePostGfxMp.get(), commonMp.get(), brecourt.get()});

        Destination destination(GameId::IW4, "mod", true);
        {
            const auto resources = LoadResources(fs::path(sourceRoot) / "main");
            const auto sourceCodePostGfxMp = LoadStockZone(sourceZoneDirectory, "code_post_gfx_mp");
            const auto sourceCommonMp = LoadStockZone(sourceZoneDirectory, "common_mp");
            const auto source = LoadStockZone(sourceZoneDirectory, "mp_backlot");
            const porting::SourceScope scope(*source, {sourceCommonMp.get(), sourceCodePostGfxMp.get()}, resources.get());
            porting::AssetPorter porter(scope, destination.m_context, stock);
            const auto model = porter.Port<IW3::AssetXModel>("vehicle_80s_sedan1_yel_destructible_mp");
            if (!model)
                FAIL(model.error());
            porter.Complete();
        }

        const auto loadedZone = WriteAndLoad(destination);
        const auto* model = loadedZone->m_pools.GetAsset<IW4::AssetXModel>("vehicle_80s_sedan1_yel_destructible_mp");
        REQUIRE(model);

        struct ExpectedGlass
        {
            const char* m_name;
            const char* m_techset;
            porting::iw3_iw4::LitSort m_sort;
            unsigned char m_sort_key;
            bool m_depth_write;
        };

        const std::array expected{
            ExpectedGlass{"mc/mtl_80s_econ_glass_outside",  "mc_l_sm_b0c0s0",   porting::iw3_iw4::LitSort::WINDOW_OUTSIDE, 25, false},
            ExpectedGlass{"mc/mtl_80s_econ_glass_inside",   "mc_l_sm_b0c0s0",   porting::iw3_iw4::LitSort::WINDOW_INSIDE,  24, false},
            ExpectedGlass{"mc/com_glass_shattered_outside", "mc_l_sm_b0c0n0s0", porting::iw3_iw4::LitSort::WINDOW_OUTSIDE, 25, true },
            ExpectedGlass{"mc/com_glass_shattered_inside",  "mc_l_sm_b0c0n0s0", porting::iw3_iw4::LitSort::WINDOW_INSIDE,  24, false},
        };

        const auto lookup = material_test::ZoneLookup(*loadedZone);
        for (const auto& glass : expected)
        {
            CAPTURE(glass.m_name);
            const auto material = std::ranges::find_if(std::span(model->Asset()->materialHandles, model->Asset()->numsurfs),
                                                       [&glass](const IW4::Material* candidate)
                                                       {
                                                           return std::string_view(candidate->info.name) == glass.m_name;
                                                       });
            REQUIRE(material != std::span(model->Asset()->materialHandles, model->Asset()->numsurfs).end());
            const auto& asset = **material;
            REQUIRE(loadedZone->m_pools.GetAsset<IW4::AssetMaterial>(glass.m_name)->Asset() == &asset);
            REQUIRE(asset.techniqueSet);
            CHECK(std::string_view(asset.techniqueSet->name) == glass.m_techset);
            CHECK(asset.info.gameFlags == 0x10);
            CHECK(asset.info.sortKey == glass.m_sort_key);
            CHECK(asset.cameraRegion == IW4::CAMERA_REGION_LIT_TRANS);

            const auto* family = porting::iw3_iw4::FindIw4LitFamily(asset.techniqueSet->name);
            REQUIRE(family);
            CHECK(family->m_blend == porting::iw3_iw4::LitBlend::BLEND);
            CHECK(!porting::iw3_iw4::CheckLitTechset(*asset.techniqueSet, *family, lookup));

            const auto properties = porting::iw3_iw4::RecoverLit(asset, *asset.techniqueSet, *family);
            if (!properties)
                FAIL(properties.error());
            CHECK(properties->m_sort == glass.m_sort);
            CHECK(properties->m_depth_write == glass.m_depth_write);
            CHECK(properties->m_alpha_test == porting::iw3_iw4::LitAlphaTest::NONE);

            for (const auto& texture : std::span(asset.textureTable, asset.textureCount))
            {
                REQUIRE(texture.u.image);
                CAPTURE(texture.u.image->name);
                CHECK(loadedZone->m_pools.GetAsset<IW4::AssetImage>(texture.u.image->name));
            }
        }
    }

    std::vector<std::pair<const IW4::XSurface*, const IW4::Material*>> SurfacesOf(const IW4::XModel& model)
    {
        std::vector<std::pair<const IW4::XSurface*, const IW4::Material*>> surfaces;
        for (auto lod = 0u; lod < model.numLods; lod++)
        {
            const auto& info = model.lodInfo[lod];
            for (auto i = 0u; i < info.numsurfs; i++)
                surfaces.emplace_back(&info.modelSurfs->surfs[i], model.materialHandles[info.surfIndex + i]);
        }
        return surfaces;
    }

    std::vector<std::pair<const IW3::XSurface*, const IW3::Material*>> SurfacesOf(const IW3::XModel& model)
    {
        std::vector<std::pair<const IW3::XSurface*, const IW3::Material*>> surfaces;
        for (auto i = 0u; i < model.numsurfs; i++)
            surfaces.emplace_back(&model.surfs[i], model.materialHandles[i]);
        return surfaces;
    }

    template<typename Material_t> std::string TechsetNameOf(const Material_t& material)
    {
        REQUIRE(material.techniqueSet);
        REQUIRE(material.techniqueSet->name);
        const std::string name = material.techniqueSet->name;
        return name.starts_with(',') ? name.substr(1) : name;
    }

    template<typename Material_t, typename Techset_t>
    porting::iw3_iw4::LitProperties CheckRecovers(const Material_t& material, const porting::iw3_iw4::LitFamily& family, const Zone& zone)
    {
        CAPTURE(material.info.name);
        const auto& techset = *static_cast<const Techset_t*>(material.techniqueSet);
        if constexpr (std::is_same_v<Material_t, IW4::Material>)
            CHECK(!porting::iw3_iw4::CheckLitTechset(techset, family, material_test::ZoneLookup(zone)));
        else
            CHECK(!porting::iw3_iw4::CheckLitTechset(techset, family));
        auto properties = porting::iw3_iw4::RecoverLit(material, techset, family);
        if (!properties)
            FAIL(properties.error());
        CHECK(properties->m_family == &family);
        return *properties;
    }

    TEST_CASE("A stock IW3 viewmodel with a reflex sight and unlit materials ports to IW4", "[porting][iw3][iw4][xmodel][reflex][unlit][stockzones]")
    {
        std::map<std::string, unsigned> sourceGameFlags;
        const auto loadedZone = PortStockAssets<IW3::AssetXModel>(GameId::IW4,
                                                                  "OAT_IW3_PATH",
                                                                  "OAT_IW4_PATH",
                                                                  "common_mp",
                                                                  {"code_post_gfx_mp", "common_mp", "mp_brecourt"},
                                                                  {"viewmodel_winchester1200_mp"},
                                                                  [](const Zone&) {});
        const auto* model = loadedZone->m_pools.GetAsset<IW4::AssetXModel>("viewmodel_winchester1200_mp");
        REQUIRE(model);

        auto reflexSurfaces = 0u;
        auto unlitSurfaces = 0u;
        for (const auto& [surface, material] : SurfacesOf(*model->Asset()))
        {
            REQUIRE(material);
            const auto techset = TechsetNameOf(*material);
            const auto* family = porting::iw3_iw4::FindIw4LitFamily(techset.c_str());
            REQUIRE(family);
            const auto properties = CheckRecovers<IW4::Material, IW4::MaterialTechniqueSet>(*material, *family, *loadedZone);

            if (family->m_shading == porting::iw3_iw4::LitShading::REFLEX_SIGHT)
            {
                reflexSurfaces++;
                CHECK(material->info.sortKey == 53);
                CHECK(material->info.gameFlags == 0);
                CHECK(material->stateFlags == 19);
                CHECK(material->cameraRegion == IW4::CAMERA_REGION_EMISSIVE);
                CHECK(properties.m_sort == porting::iw3_iw4::LitSort::VIEWMODEL_EFFECT);
                REQUIRE(material->textureCount == 2);
                CHECK(material->textureTable[0].semantic == 2);
                CHECK(material->textureTable[1].semantic == 2);
                REQUIRE(material->constantCount == 1);
                CHECK(std::string_view(material->constantTable[0].name, 11) == "detailScale");
                for (auto v = 0u; v < surface->vertCount; v++)
                    CHECK(surface->verts0[v].binormalSign == 1.0f);
            }
            else if (family->m_shading == porting::iw3_iw4::LitShading::UNLIT)
            {
                unlitSurfaces++;
                CHECK(material->info.sortKey == (family->m_blend == porting::iw3_iw4::LitBlend::BLEND ? 29 : 1));
            }
        }
        CHECK(reflexSurfaces > 0u);
        CHECK(unlitSurfaces > 0u);
    }

    TEST_CASE("Stock IW3 foliage selects the IW4 ambient set by its shadow flag", "[porting][iw3][iw4][xmodel][ambient][stockzones]")
    {
        std::map<std::string, unsigned> sourceGameFlags;
        const auto loadedZone =
            PortStockAssets<IW3::AssetXModel>(GameId::IW4,
                                              "OAT_IW3_PATH",
                                              "OAT_IW4_PATH",
                                              "mp_broadcast",
                                              {"code_post_gfx_mp", "common_mp", "mp_brecourt"},
                                              {"foliage_hedge_wall_2", "foliage_grass_tuft_tallnarrow", "foliage_shrub_group01", "com_tv1_screen"},
                                              [&sourceGameFlags](const Zone& source)
                                              {
                                                  for (const auto* material : source.m_pools.PoolAssets<IW3::AssetMaterial>())
                                                      sourceGameFlags[material->m_name] = material->Asset()->info.gameFlags;
                                              });

        std::set<std::string> ambientSets;
        auto unlitSurfaces = 0u;
        for (const auto* modelName : {"foliage_hedge_wall_2", "foliage_grass_tuft_tallnarrow", "foliage_shrub_group01", "com_tv1_screen"})
        {
            CAPTURE(modelName);
            const auto* model = loadedZone->m_pools.GetAsset<IW4::AssetXModel>(modelName);
            REQUIRE(model);
            for (const auto& [surface, material] : SurfacesOf(*model->Asset()))
            {
                REQUIRE(material);
                const auto techset = TechsetNameOf(*material);
                const auto* family = porting::iw3_iw4::FindIw4LitFamily(techset.c_str());
                REQUIRE(family);
                const auto properties = CheckRecovers<IW4::Material, IW4::MaterialTechniqueSet>(*material, *family, *loadedZone);
                if (family->m_shading == porting::iw3_iw4::LitShading::AMBIENT)
                {
                    REQUIRE(sourceGameFlags.contains(material->info.name));
                    const auto flags = sourceGameFlags[material->info.name];
                    const auto casts = (flags & 0x40u) != 0;
                    CHECK(family->m_shadow == casts);
                    CHECK(techset == (casts ? "mc_ambient_t0c0" : "mc_ambient_t0c0_nocast"));
                    CHECK(material->info.gameFlags == ((casts ? 0x80u : 0u) | (flags & 0x04u)));
                    CHECK(material->info.sortKey == 0);
                    CHECK(material->stateFlags == 58);
                    CHECK(properties.m_cull == porting::iw3_iw4::LitCull::NONE);
                    CHECK(properties.m_alpha_test == porting::iw3_iw4::LitAlphaTest::GE128);
                    ambientSets.emplace(techset);
                }
                else if (family->m_shading == porting::iw3_iw4::LitShading::UNLIT)
                    unlitSurfaces++;
            }
        }
        CHECK(ambientSets == std::set<std::string>{"mc_ambient_t0c0", "mc_ambient_t0c0_nocast"});
        CHECK(unlitSurfaces > 0u);
    }

    TEST_CASE("Stock IW4 foliage, lights and non-casting lit models port to IW3", "[porting][iw4][iw3][xmodel][ambient][unlit][nocast][stockzones]")
    {
        std::map<std::string, std::string> sourceTechsets;
        std::map<std::string, unsigned> sourceGameFlags;
        const std::vector<std::string> models{"foliage_poppy", "foliage_pacific_flowers03", "foliage_litegrass_smallsquareclump", "dt_light_on"};
        const auto loadedZone = PortStockAssets<IW4::AssetXModel>(GameId::IW3,
                                                                  "OAT_IW4_PATH",
                                                                  "OAT_IW3_PATH",
                                                                  "mp_afghan",
                                                                  {"code_post_gfx_mp", "common_mp", "mp_overgrown", "mp_showdown"},
                                                                  models,
                                                                  [&sourceTechsets, &sourceGameFlags](const Zone& source)
                                                                  {
                                                                      for (const auto* material : source.m_pools.PoolAssets<IW4::AssetMaterial>())
                                                                      {
                                                                          if (!material->Asset()->techniqueSet)
                                                                              continue;
                                                                          sourceTechsets[material->m_name] = TechsetNameOf(*material->Asset());
                                                                          sourceGameFlags[material->m_name] = material->Asset()->info.gameFlags;
                                                                      }
                                                                  });

        std::set<std::string> sourceSets;
        for (const auto& modelName : models)
        {
            CAPTURE(modelName);
            const auto* model = loadedZone->m_pools.GetAsset<IW3::AssetXModel>(modelName);
            REQUIRE(model);
            for (const auto& [surface, material] : SurfacesOf(*model->Asset()))
            {
                REQUIRE(material);
                const auto techset = TechsetNameOf(*material);
                REQUIRE(sourceTechsets.contains(material->info.name));
                const auto& sourceTechset = sourceTechsets[material->info.name];
                const auto flags = sourceGameFlags[material->info.name];
                const auto* sourceFamily = porting::iw3_iw4::FindIw4LitFamily(sourceTechset.c_str());
                REQUIRE(sourceFamily);
                sourceSets.emplace(sourceTechset);
                CHECK(techset == sourceFamily->m_iw3_techset);
                CHECK(material->info.gameFlags == (sourceFamily->m_iw3_game_flags | (flags & 0x04u)));
                const auto candidates = porting::iw3_iw4::FindIw3LitFamilies(techset.c_str());
                const auto family = std::ranges::find(candidates, sourceFamily);
                REQUIRE(family != candidates.end());
                const auto properties = CheckRecovers<IW3::Material, IW3::MaterialTechniqueSet>(*material, **family, *loadedZone);
                if (sourceFamily->m_shading == porting::iw3_iw4::LitShading::AMBIENT)
                    CHECK(material->info.sortKey == 3);
                else
                    CHECK(material->info.sortKey == 4);
                CHECK(properties.m_family == sourceFamily);
            }
        }
        CHECK(sourceSets.contains("mc_ambient_t0c0"));
        CHECK(sourceSets.contains("mc_ambient_t0c0_nocast"));
        CHECK(sourceSets.contains("mc_l_sm_r0c0n0s0_nocast"));
        CHECK(sourceSets.contains("mc_unlit_replace_lin_nocast"));
    }

    TEST_CASE("A stock IW4 viewmodel with a reflex sight ports to IW3 with positive binormal signs", "[porting][iw4][iw3][xmodel][reflex][stockzones]")
    {
        auto sourceNegative = 0u;
        const auto loadedZone = PortStockAssets<IW4::AssetXModel>(GameId::IW3,
                                                                  "OAT_IW4_PATH",
                                                                  "OAT_IW3_PATH",
                                                                  "so_bridge",
                                                                  {"code_post_gfx_mp", "common_mp"},
                                                                  {"viewmodel_g36c"},
                                                                  [&sourceNegative](const Zone& source)
                                                                  {
                                                                      const auto* model = source.m_pools.GetAsset<IW4::AssetXModel>("viewmodel_g36c");
                                                                      REQUIRE(model);
                                                                      for (const auto& [surface, material] : SurfacesOf(*model->Asset()))
                                                                      {
                                                                          if (!material->techniqueSet || TechsetNameOf(*material) != "mc_reflexsight")
                                                                              continue;
                                                                          for (auto v = 0u; v < surface->vertCount; v++)
                                                                              sourceNegative += surface->verts0[v].binormalSign < 0.0f ? 1u : 0u;
                                                                      }
                                                                  });
        const auto* model = loadedZone->m_pools.GetAsset<IW3::AssetXModel>("viewmodel_g36c");
        REQUIRE(model);

        auto reflexSurfaces = 0u;
        for (const auto& [surface, material] : SurfacesOf(*model->Asset()))
        {
            REQUIRE(material);
            if (TechsetNameOf(*material) != "mc_reflexsight")
                continue;
            reflexSurfaces++;
            const auto* family = porting::iw3_iw4::FindIw3LitFamily("mc_reflexsight");
            const auto properties = CheckRecovers<IW3::Material, IW3::MaterialTechniqueSet>(*material, *family, *loadedZone);
            CHECK(material->info.sortKey == 59);
            CHECK(material->stateFlags == 16);
            CHECK(material->cameraRegion == IW3::CAMERA_REGION_EMISSIVE);
            CHECK(properties.m_sort == porting::iw3_iw4::LitSort::VIEWMODEL_EFFECT);
            for (auto v = 0u; v < surface->vertCount; v++)
                CHECK(surface->verts0[v].binormalSign == 1.0f);
        }
        CHECK(reflexSurfaces > 0u);
        CHECK(sourceNegative > 0u);
    }

    TEST_CASE("A reflex sight surface shared with a lit model keeps its binormal signs there", "[porting][iw4][iw3][xmodel][reflex][stockzones]")
    {
        std::vector<unsigned> reflexIndices;
        std::vector<std::vector<float>> sourceSigns;
        const auto loadedZone = PortStockAssets<IW4::AssetXModel>(
            GameId::IW3,
            "OAT_IW4_PATH",
            "OAT_IW3_PATH",
            "so_bridge",
            {"code_post_gfx_mp", "common_mp"},
            {"viewmodel_g36c", "viewmodel_g36c_shared"},
            [&reflexIndices, &sourceSigns](Zone& source)
            {
                const auto* info = source.m_pools.GetAsset<IW4::AssetXModel>("viewmodel_g36c");
                REQUIRE(info);
                const auto& stock = *info->Asset();
                const auto surfaces = SurfacesOf(stock);

                const IW4::Material* lit = nullptr;
                for (auto i = 0u; i < surfaces.size(); i++)
                {
                    const auto name = surfaces[i].second->techniqueSet ? TechsetNameOf(*surfaces[i].second) : std::string();
                    if (name == "mc_reflexsight")
                    {
                        reflexIndices.emplace_back(i);
                        auto& signs = sourceSigns.emplace_back();
                        for (auto v = 0u; v < surfaces[i].first->vertCount; v++)
                            signs.emplace_back(surfaces[i].first->verts0[v].binormalSign);
                    }
                    else if (!lit)
                        lit = surfaces[i].second;
                }
                REQUIRE(!reflexIndices.empty());
                REQUIRE(lit);

                auto& memory = source.Memory();
                auto* shared = memory.Alloc<IW4::XModel>();
                *shared = stock;
                shared->name = memory.Dup("viewmodel_g36c_shared");
                shared->materialHandles = memory.Alloc<IW4::Material*>(stock.numsurfs);
                std::copy_n(stock.materialHandles, stock.numsurfs, shared->materialHandles);
                for (const auto index : reflexIndices)
                    shared->materialHandles[index] = const_cast<IW4::Material*>(lit);
                source.m_pools.AddAsset(IW4::ASSET_TYPE_XMODEL, "viewmodel_g36c_shared", shared, info->m_dependencies, {}, {});
            });

        const auto* original = loadedZone->m_pools.GetAsset<IW3::AssetXModel>("viewmodel_g36c");
        const auto* shared = loadedZone->m_pools.GetAsset<IW3::AssetXModel>("viewmodel_g36c_shared");
        REQUIRE(original);
        REQUIRE(shared);
        const auto originalSurfaces = SurfacesOf(*original->Asset());
        const auto sharedSurfaces = SurfacesOf(*shared->Asset());

        auto negative = 0u;
        for (auto r = 0u; r < reflexIndices.size(); r++)
        {
            const auto index = reflexIndices[r];
            CAPTURE(index);
            CHECK(TechsetNameOf(*originalSurfaces[index].second) == "mc_reflexsight");
            CHECK(TechsetNameOf(*sharedSurfaces[index].second).starts_with("mc_l_sm_"));
            REQUIRE(sharedSurfaces[index].first->vertCount == sourceSigns[r].size());
            for (auto v = 0u; v < sourceSigns[r].size(); v++)
            {
                CHECK(originalSurfaces[index].first->verts0[v].binormalSign == 1.0f);
                CHECK(sharedSurfaces[index].first->verts0[v].binormalSign == sourceSigns[r][v]);
                negative += sourceSigns[r][v] < 0.0f ? 1u : 0u;
            }
        }
        CHECK(negative > 0u);
    }

    struct SourceDecal
    {
        unsigned m_sort_key;
        unsigned m_polygon_offset;
        unsigned m_game_flags;
    };

    template<typename Material_t> unsigned MainPolygonOffset(const Material_t& material, const unsigned litSlot)
    {
        const auto* entries = reinterpret_cast<const unsigned char*>(material.stateBitsEntry);
        REQUIRE(entries[litSlot] != 0xff);
        return (material.stateBitsTable[entries[litSlot]].loadBits.raw[1] >> 4) & 3u;
    }

    template<typename Model_t, typename Material_t, typename Techset_t, typename MaterialAsset_t, typename TechsetAsset_t, typename ImageAsset_t>
    void CheckDecalModel(const Zone& loadedZone,
                         const std::string& modelName,
                         const std::map<std::string, SourceDecal>& source,
                         const bool iw4,
                         const unsigned litSlot,
                         const std::map<unsigned, std::pair<unsigned, porting::iw3_iw4::LitSort>>& sorts)
    {
        const auto* model = loadedZone.m_pools.GetAsset<Model_t>(modelName);
        REQUIRE(model);

        auto decals = 0u;
        for (const auto& [surface, material] : SurfacesOf(*model->Asset()))
        {
            REQUIRE(material);
            CAPTURE(material->info.name);
            const auto* info = loadedZone.m_pools.GetAsset<MaterialAsset_t>(material->info.name);
            REQUIRE(info);
            CHECK(info->Asset() == material);
            CHECK(std::ranges::find(model->m_dependencies, info) != model->m_dependencies.end());
            REQUIRE(material->techniqueSet);
            CHECK(loadedZone.m_pools.GetAsset<TechsetAsset_t>(material->techniqueSet->name));
            for (const auto& texture : std::span(material->textureTable, material->textureCount))
            {
                REQUIRE(texture.u.image);
                CHECK(loadedZone.m_pools.GetAsset<ImageAsset_t>(texture.u.image->name));
            }

            const auto& expected = source.at(material->info.name);
            const auto sort = sorts.find(expected.m_sort_key);
            if (sort == sorts.end())
                continue;
            decals++;

            const auto* family =
                iw4 ? porting::iw3_iw4::FindIw4LitFamily(material->techniqueSet->name) : porting::iw3_iw4::FindIw3LitFamily(material->techniqueSet->name);
            REQUIRE(family);
            const auto properties = CheckRecovers<Material_t, Techset_t>(*material, *family, loadedZone);
            CHECK(material->info.sortKey == sort->second.first);
            CHECK(properties.m_sort == sort->second.second);
            CHECK(MainPolygonOffset(*material, litSlot) == expected.m_polygon_offset);
            CHECK(static_cast<unsigned>(properties.m_polygon_offset) == expected.m_polygon_offset);
            CHECK(((material->stateFlags & 0x4u) != 0) == (expected.m_polygon_offset != 0));
            if (iw4)
            {
                CHECK(material->cameraRegion == IW4::CAMERA_REGION_LIT_TRANS);
                CHECK(material->info.gameFlags == expected.m_game_flags);
            }
            else
            {
                CHECK(material->cameraRegion == IW3::CAMERA_REGION_LIT);
                CHECK(material->info.gameFlags == ((expected.m_game_flags & ~0x5u) | ((expected.m_game_flags & 0x5u) ? 0x4u : 0u)));
            }
        }
        CHECK(decals > 0u);
    }

    TEST_CASE("A stock IW3 model with static decals ports to IW4", "[porting][iw3][iw4][xmodel][decal][stockzones]")
    {
        std::map<std::string, SourceDecal> source;
        const auto loadedZone =
            PortStockAssets<IW3::AssetXModel>(GameId::IW4,
                                              "OAT_IW3_PATH",
                                              "OAT_IW4_PATH",
                                              "mp_convoy",
                                              {"code_post_gfx_mp", "common_mp", "mp_brecourt"},
                                              {"vehicle_m1a1_abrams_d_static_turret"},
                                              [&source](const Zone& zone)
                                              {
                                                  const auto* model = zone.m_pools.GetAsset<IW3::AssetXModel>("vehicle_m1a1_abrams_d_static_turret");
                                                  REQUIRE(model);
                                                  for (const auto& [surface, material] : SurfacesOf(*model->Asset()))
                                                  {
                                                      if (material->techniqueSet)
                                                          source[material->info.name] =
                                                              SourceDecal{.m_sort_key = material->info.sortKey,
                                                                          .m_polygon_offset = MainPolygonOffset(*material, IW3::TECHNIQUE_LIT),
                                                                          .m_game_flags = material->info.gameFlags};
                                                  }
                                                  CHECK(std::ranges::any_of(source,
                                                                            [](const auto& entry)
                                                                            {
                                                                                return entry.second.m_sort_key == 12u && entry.second.m_polygon_offset == 1u;
                                                                            }));
                                              });

        CheckDecalModel<IW4::AssetXModel, IW4::Material, IW4::MaterialTechniqueSet, IW4::AssetMaterial, IW4::AssetTechniqueSet, IW4::AssetImage>(
            *loadedZone,
            "vehicle_m1a1_abrams_d_static_turret",
            source,
            true,
            IW4::TECHNIQUE_LIT,
            {
                {12u, {9u, porting::iw3_iw4::LitSort::STATIC_DECAL}}
        });
    }

    TEST_CASE("A stock IW4 model with static decals ports to IW3", "[porting][iw4][iw3][xmodel][decal][stockzones]")
    {
        std::map<std::string, SourceDecal> source;
        const auto loadedZone =
            PortStockAssets<IW4::AssetXModel>(GameId::IW3,
                                              "OAT_IW4_PATH",
                                              "OAT_IW3_PATH",
                                              "mp_boneyard",
                                              {"code_post_gfx_mp", "common_mp"},
                                              {"vehicle_f15_landed_no_missile"},
                                              [&source](const Zone& zone)
                                              {
                                                  const auto* model = zone.m_pools.GetAsset<IW4::AssetXModel>("vehicle_f15_landed_no_missile");
                                                  REQUIRE(model);
                                                  for (const auto& [surface, material] : SurfacesOf(*model->Asset()))
                                                  {
                                                      if (material->techniqueSet)
                                                          source[material->info.name] =
                                                              SourceDecal{.m_sort_key = material->info.sortKey,
                                                                          .m_polygon_offset = MainPolygonOffset(*material, IW4::TECHNIQUE_LIT),
                                                                          .m_game_flags = material->info.gameFlags};
                                                  }
                                                  CHECK(std::ranges::any_of(source,
                                                                            [](const auto& entry)
                                                                            {
                                                                                return entry.second.m_sort_key == 9u && (entry.second.m_game_flags & 0x1u) != 0;
                                                                            }));
                                              });

        CheckDecalModel<IW3::AssetXModel, IW3::Material, IW3::MaterialTechniqueSet, IW3::AssetMaterial, IW3::AssetTechniqueSet, IW3::AssetImage>(
            *loadedZone,
            "vehicle_f15_landed_no_missile",
            source,
            false,
            IW3::TECHNIQUE_LIT,
            {
                {9u, {12u, porting::iw3_iw4::LitSort::STATIC_DECAL}}
        });
    }

    TEST_CASE("A stock IW3 viewmodel whose reflex sight has negative binormal signs ports with its normals negated and positive signs after the source "
              "zones are gone",
              "[porting][iw3][iw4][xmodel][reflex][stockzones]")
    {
        const auto* sourceRoot = std::getenv("OAT_IW3_PATH");
        const auto* destinationRoot = std::getenv("OAT_IW4_PATH");
        if (!sourceRoot || !destinationRoot)
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        const fs::path sourceZoneDirectory = fs::path(sourceRoot) / "zone" / "english";
        const fs::path destinationZoneDirectory = fs::path(destinationRoot) / "zone" / "english";
        const auto codePostGfxMp = LoadStockZone(destinationZoneDirectory, "code_post_gfx_mp");
        const auto commonMp = LoadStockZone(destinationZoneDirectory, "common_mp");
        const porting::DestinationStock stock({codePostGfxMp.get(), commonMp.get()});

        const auto resources = LoadResources(fs::path(sourceRoot) / "main");
        const auto codePostGfx = LoadStockZone(sourceZoneDirectory, "code_post_gfx");
        const auto common = LoadStockZone(sourceZoneDirectory, "common");
        const auto source = LoadStockZone(sourceZoneDirectory, "killhouse");
        const porting::SourceScope scope(*source, {codePostGfx.get(), common.get()}, resources.get());
        Destination destination(GameId::IW4, "mod", true);
        std::string destinationName;
        {
            porting::AssetPorter porter(scope, destination.m_context, stock);
            const auto result = porter.Port<IW3::AssetXModel>("viewmodel_g36c");
            if (!result)
                FAIL(result.error());
            destinationName = porter.DestinationNameOf(IW3::ASSET_TYPE_XMODEL, "viewmodel_g36c").value_or("viewmodel_g36c");
            porter.Complete();
        }

        const auto* sourceModel = source->m_pools.GetAsset<IW3::AssetXModel>("viewmodel_g36c");
        REQUIRE(sourceModel);
        const auto loaded = WriteAndLoad(destination);
        const auto* model = loaded->m_pools.GetAsset<IW4::AssetXModel>(destinationName);
        REQUIRE(model);
        REQUIRE(model->Asset()->numsurfs == sourceModel->Asset()->numsurfs);

        auto negated = 0u;
        auto reflexSurfaces = 0u;
        for (auto lod = 0u; lod < model->Asset()->numLods; lod++)
        {
            const auto& info = model->Asset()->lodInfo[lod];
            REQUIRE(info.modelSurfs);
            REQUIRE(info.modelSurfs->numsurfs == info.numsurfs);
            for (auto j = 0u; j < info.numsurfs; j++)
            {
                const auto i = info.surfIndex + j;
                REQUIRE(i < sourceModel->Asset()->numsurfs);
                const auto* material = sourceModel->Asset()->materialHandles[i];
                REQUIRE(material);
                const auto& sourceSurface = sourceModel->Asset()->surfs[i];
                const auto& surface = info.modelSurfs->surfs[j];
                REQUIRE(surface.vertCount == sourceSurface.vertCount);
                const auto reflex = std::string_view(material->info.name) == "mc/mtl_weapon_red_dot";
                if (reflex)
                    reflexSurfaces++;
                for (auto v = 0u; v < surface.vertCount; v++)
                {
                    const auto& sourceVertex = sourceSurface.verts0[v];
                    const auto& vertex = surface.verts0[v];
                    const auto flip = reflex && sourceVertex.binormalSign == -1.0f;
                    CHECK(vertex.binormalSign == (flip ? 1.0f : sourceVertex.binormalSign));
                    for (auto component = 0u; component < 3u; component++)
                    {
                        const auto sourcePacked = static_cast<unsigned char>(sourceVertex.normal.array[component]);
                        const auto packed = static_cast<unsigned char>(vertex.normal.array[component]);
                        CHECK(packed == (flip ? 254u - sourcePacked : sourcePacked));
                    }
                    CHECK(std::memcmp(&vertex.tangent, &sourceVertex.tangent, sizeof(vertex.tangent)) == 0);
                    CHECK(std::memcmp(&vertex.xyz, &sourceVertex.xyz, sizeof(vertex.xyz)) == 0);
                    if (flip)
                        negated++;
                }
            }
        }
        CHECK(reflexSurfaces > 0u);
        CHECK(negated > 0u);
    }

    TEST_CASE("Stock IW3 models port to IW4", "[.stock][porting][iw3][iw4][xmodel][zoneshard]")
    {
        PortStockModels<IW3::AssetXModel, IW4::AssetXModel>(GameId::IW3, GameId::IW4, "OAT_IW3_PATH", "OAT_IW4_PATH", IW3_ZONES, {"mp_brecourt"});
    }

    TEST_CASE("Stock IW4 models port to IW3", "[.stock][porting][iw4][iw3][xmodel][zoneshard]")
    {
        PortStockModels<IW4::AssetXModel, IW3::AssetXModel>(
            GameId::IW4, GameId::IW3, "OAT_IW4_PATH", "OAT_IW3_PATH", IW4_ZONES, {"mp_overgrown", "mp_showdown"});
    }
} // namespace
