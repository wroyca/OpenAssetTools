#include "Game/IW3/IW3.h"
#include "Game/IW3IW4/Material/Material2d.h"
#include "Game/IW3IW4/Material/MaterialLit.h"
#include "Game/IW4/IW4.h"
#include "MaterialTestUtils.h"
#include "Porting/AssetPorter.h"
#include "PortingTestUtils.h"
#include "StockTestUtils.h"

#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <format>
#include <iostream>
#include <map>
#include <set>
#include <string>
#include <vector>

using namespace porting_test;
using namespace stock_test;

namespace
{
    struct MaterialFields
    {
        std::string m_techset;
        std::vector<std::string> m_images;
        std::vector<unsigned> m_samplers;
        std::vector<unsigned> m_semantics;
        unsigned m_sort_key;
        unsigned m_game_flags;
        unsigned m_surface_type_bits;
        unsigned m_state_flags;
        unsigned m_camera_region;
        std::vector<unsigned> m_entries;
        std::vector<std::pair<unsigned, unsigned>> m_bits;
        std::vector<std::array<float, 4>> m_constants;

        bool operator==(const MaterialFields& other) const = default;
    };

    std::string TechsetName(const char* name)
    {
        std::string result = name ? name : "";
        if (result.starts_with(','))
            result.erase(0, 1);
        return result;
    }

    bool IsSupportedTechset(const char* name)
    {
        const auto techset = TechsetName(name);
        return techset == porting::iw3_iw4::TECHSET_2D || porting::iw3_iw4::FindIw3LitFamily(techset.c_str())
               || porting::iw3_iw4::FindIw4LitFamily(techset.c_str());
    }

    template<typename Material_t> std::optional<MaterialFields> FieldsOf(const Material_t& material, const size_t entryCount)
    {
        if (!material.techniqueSet || !IsSupportedTechset(material.techniqueSet->name))
            return std::nullopt;

        MaterialFields fields{};
        fields.m_techset = TechsetName(material.techniqueSet->name);
        for (auto i = 0u; i < material.textureCount; i++)
        {
            const auto& texture = material.textureTable[i];
            const auto* textureImage =
                texture.semantic == decltype(texture.semantic)(0xB) ? (texture.u.water ? texture.u.water->image : nullptr) : texture.u.image;
            std::string image = textureImage && textureImage->name ? textureImage->name : "";
            if (image.starts_with(','))
                image.erase(0, 1);
            unsigned char samplerState;
            std::memcpy(&samplerState, &texture.samplerState, 1);
            fields.m_images.emplace_back(std::move(image));
            fields.m_samplers.emplace_back(samplerState);
            fields.m_semantics.emplace_back(texture.semantic);
        }
        fields.m_sort_key = material.info.sortKey;
        fields.m_game_flags = material.info.gameFlags;
        fields.m_surface_type_bits = material.info.surfaceTypeBits;
        fields.m_state_flags = material.stateFlags;
        fields.m_camera_region = material.cameraRegion;
        for (auto i = 0u; i < entryCount; i++)
            fields.m_entries.emplace_back(static_cast<unsigned char>(material.stateBitsEntry[i]));
        for (auto i = 0u; i < material.stateBitsCount; i++)
            fields.m_bits.emplace_back(material.stateBitsTable[i].loadBits.raw[0], material.stateBitsTable[i].loadBits.raw[1]);
        for (auto i = 0u; i < material.constantCount; i++)
        {
            const auto& literal = material.constantTable[i].literal;
            fields.m_constants.emplace_back(std::array{literal.x, literal.y, literal.z, literal.w});
        }
        return fields;
    }

    template<typename MaterialAsset_t>
    std::map<std::string, std::vector<MaterialFields>>
        StockMaterials(const fs::path& zoneDirectory, const std::vector<std::string>& zones, const size_t entryCount)
    {
        std::map<std::string, std::vector<MaterialFields>> materials;
        for (const auto& zoneName : zones)
        {
            const auto zone = LoadStockZone(zoneDirectory, zoneName);
            for (const auto* material : zone->m_pools.template PoolAssets<MaterialAsset_t>())
            {
                if (material->IsReference())
                    continue;

                if (auto fields = FieldsOf(*material->Asset(), entryCount))
                {
                    auto& variants = materials[material->m_name];
                    if (std::ranges::find(variants, *fields) == variants.end())
                        variants.emplace_back(std::move(*fields));
                }
            }
        }

        return materials;
    }

    void CompareFields(const std::string& name,
                       const MaterialFields& ported,
                       const MaterialFields& expected,
                       std::map<std::string, unsigned>& mismatches,
                       std::map<std::string, std::string>& examples)
    {
        const auto family = ported.m_techset == "2d" ? std::string("2d") : std::string("lit");
        auto mismatch = [&mismatches, &examples, &family, &name](const std::string& what)
        {
            const auto key = std::format("{}: {}", family, what);
            mismatches[key]++;
            examples.try_emplace(key, name);
        };

        if (ported.m_techset != expected.m_techset)
            mismatch(std::format("technique set {} instead of {}", ported.m_techset, expected.m_techset));
        if (ported.m_samplers != expected.m_samplers)
            mismatch("sampler states");
        if (ported.m_semantics != expected.m_semantics)
            mismatch("semantics");
        if (ported.m_sort_key != expected.m_sort_key)
            mismatch(std::format("sortKey {} instead of {}", ported.m_sort_key, expected.m_sort_key));
        if (ported.m_game_flags != expected.m_game_flags)
            mismatch("gameFlags");
        if (ported.m_surface_type_bits != expected.m_surface_type_bits)
            mismatch("surfaceTypeBits");
        if (ported.m_state_flags != expected.m_state_flags)
            mismatch("stateFlags");
        if (ported.m_camera_region != expected.m_camera_region)
            mismatch("cameraRegion");
        if (ported.m_entries != expected.m_entries || ported.m_bits != expected.m_bits)
            mismatch("state bits");
        if (ported.m_constants.size() != expected.m_constants.size())
            mismatch("constant count");
        else if (ported.m_constants != expected.m_constants)
        {
            if (family == "lit" && ported.m_constants.size() == 2)
            {
                const auto& portedEnv = ported.m_constants[0];
                const auto& expectedEnv = expected.m_constants[0];
                const auto sameAuthoring = portedEnv[0] == expectedEnv[0] && portedEnv[1] == expectedEnv[1] && portedEnv[2] == expectedEnv[2];
                if (!sameAuthoring)
                    mismatch("envMapParms authored differently (min, max or exponent)");
                else if (portedEnv[3] != expectedEnv[3])
                    mismatch(std::format("envMapParms w {} instead of {}", portedEnv[3], expectedEnv[3]));
                if (ported.m_constants[1] != expected.m_constants[1])
                    mismatch("colorTint");
            }
            else
                mismatch("constants");
        }
    }

    template<typename SourceMaterialAsset_t, typename SourceXModelAsset_t, typename DestinationMaterialAsset_t, typename DestinationTechsetAsset_t>
    void PortStockMaterials(const GameId sourceGame,
                            const GameId destinationGame,
                            const char* sourceVariable,
                            const char* destinationVariable,
                            const std::vector<std::string>& sourceZones,
                            const std::vector<std::string>& destinationZones,
                            const size_t destinationEntryCount,
                            const std::vector<std::string>& extraStockZones)
    {
        const auto* sourceRoot = std::getenv(sourceVariable);
        const auto* destinationRoot = std::getenv(destinationVariable);
        if (!sourceRoot || !destinationRoot)
            SKIP(std::format("{} and {} must be set", sourceVariable, destinationVariable));

        const fs::path sourceZoneDirectory = fs::path(sourceRoot) / "zone" / "english";
        const fs::path destinationZoneDirectory = fs::path(destinationRoot) / "zone" / "english";
        const auto resources = LoadResources(fs::path(sourceRoot) / "main");

        const auto destinationMaterials = StockMaterials<DestinationMaterialAsset_t>(destinationZoneDirectory, destinationZones, destinationEntryCount);
        const auto codePostGfx = LoadStockZone(destinationZoneDirectory, "code_post_gfx");
        const auto codePostGfxMp = LoadStockZone(destinationZoneDirectory, "code_post_gfx_mp");
        const auto commonMp = LoadStockZone(destinationZoneDirectory, "common_mp");
        std::vector<std::unique_ptr<Zone>> extraZones;
        std::vector<const Zone*> stockZones{codePostGfx.get(), codePostGfxMp.get(), commonMp.get()};
        for (const auto& name : extraStockZones)
            stockZones.emplace_back(extraZones.emplace_back(LoadStockZone(destinationZoneDirectory, name)).get());
        if constexpr (std::is_same_v<DestinationMaterialAsset_t, IW4::AssetMaterial>)
            AddAdmittedTechniques(destinationZoneDirectory, extraZones, stockZones);
        const auto stock = porting_test::SurveyStock(porting_test::ComparisonStock(stockZones));

        auto materialCount = 0u;
        auto supportedCount = 0u;
        auto portedCount = 0u;
        auto comparedCount = 0u;
        auto matchingCount = 0u;
        std::map<std::string, unsigned> portedByFamily;
        std::map<std::string, unsigned> failures;
        std::map<std::string, unsigned> mismatches;
        std::map<std::string, std::string> mismatchExamples;
        std::map<std::string, std::unique_ptr<Zone>> dependencyZones;
        std::map<std::string, std::optional<std::string>> materialResults;
        std::map<std::string, std::set<std::string>> modelBlockers;

        auto shardIndex = 0u;
        auto shardCount = 1u;
        if (const auto* shard = std::getenv("OAT_SURVEY_SHARD"))
        {
            const std::string text(shard);
            shardIndex = static_cast<unsigned>(std::stoul(text.substr(0, text.find('/'))));
            shardCount = static_cast<unsigned>(std::stoul(text.substr(text.find('/') + 1u)));
        }

        auto zoneIndex = 0u;
        for (const auto& zoneName : sourceZones)
        {
            if (zoneIndex++ % shardCount != shardIndex)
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

            Destination destination(destinationGame, zoneName + "_materials", true);
            std::vector<std::string> ported;
            {
                const auto source = LoadStockZone(sourceZoneDirectory, zoneName);
                const porting::SourceScope scope(*source, dependencies, resources.get());

                auto portAlone = [&scope, &stock, destinationGame, &zoneName](const std::string& name)
                {
                    Destination alone(destinationGame, zoneName + "_alone");
                    porting::AssetPorter porter(scope, alone.m_context, stock);
                    auto result = porter.template Port<SourceMaterialAsset_t>(name);
                    std::optional<MaterialFields> fields;
                    if (result)
                        fields = FieldsOf(*static_cast<typename DestinationMaterialAsset_t::Type*>((*result)->m_ptr),
                                          std::extent_v<decltype(DestinationMaterialAsset_t::Type::stateBitsEntry)>);
                    return std::make_pair(result ? std::optional<std::string>() : std::optional<std::string>(result.error()), fields);
                };

                for (const auto* material : source->m_pools.template PoolAssets<SourceMaterialAsset_t>())
                {
                    if (material->IsReference())
                        continue;

                    materialCount++;
                    const auto* techset = material->Asset()->techniqueSet;
                    if (techset && IsSupportedTechset(techset->name))
                        supportedCount++;

                    auto [error, portedFields] = portAlone(material->m_name);
                    materialResults.try_emplace(material->m_name, error);
                    if (error)
                    {
                        failures[Generalize(*error)]++;
                        continue;
                    }

                    portedCount++;
                    ported.emplace_back(material->m_name);
                    REQUIRE(portedFields);
                    portedByFamily[portedFields->m_techset]++;

                    const auto stockVariants = destinationMaterials.find(material->m_name);
                    if (stockVariants == destinationMaterials.end() || stockVariants->second.size() != 1
                        || stockVariants->second[0].m_images != portedFields->m_images)
                        continue;

                    comparedCount++;
                    if (*portedFields == stockVariants->second[0])
                        matchingCount++;
                    else
                        CompareFields(material->m_name, *portedFields, stockVariants->second[0], mismatches, mismatchExamples);
                }

                for (const auto* model : source->m_pools.template PoolAssets<SourceXModelAsset_t>())
                {
                    if (model->IsReference() || modelBlockers.contains(model->m_name))
                        continue;

                    auto& blockers = modelBlockers[model->m_name];
                    const auto& xmodel = *model->Asset();
                    for (auto i = 0u; i < xmodel.numsurfs; i++)
                    {
                        const auto* material = xmodel.materialHandles ? xmodel.materialHandles[i] : nullptr;
                        if (!material)
                        {
                            blockers.emplace("<no material>");
                            continue;
                        }

                        std::string name = material->info.name;
                        if (name.starts_with(','))
                            name.erase(0, 1);

                        auto result = materialResults.find(name);
                        if (result == materialResults.end())
                            result = materialResults.emplace(name, portAlone(name).first).first;

                        if (result->second)
                        {
                            const auto* resolved = scope.Resolve(SourceMaterialAsset_t::EnumEntry, name);
                            const auto* resolvedTechset =
                                resolved ? static_cast<const typename SourceMaterialAsset_t::Type*>(resolved->m_ptr)->techniqueSet : nullptr;
                            std::string family = resolvedTechset && resolvedTechset->name ? resolvedTechset->name : "<unknown>";
                            if (family.starts_with(','))
                                family.erase(0, 1);
                            blockers.emplace(IsSupportedTechset(family.c_str()) ? std::format("{} (refused)", family) : family);
                        }
                    }
                }

                porting::AssetPorter porter(scope, destination.m_context, stock);
                for (const auto& name : ported)
                    REQUIRE(porter.template Port<SourceMaterialAsset_t>(name));
                porter.Complete();
            }

            if (ported.empty())
                continue;

            const auto loadedZone = WriteAndLoad(destination);
            const auto lookup = material_test::ZoneLookup(*loadedZone);
            for (const auto& name : ported)
            {
                CAPTURE(name);
                const auto* material = loadedZone->m_pools.template GetAsset<DestinationMaterialAsset_t>(name);
                REQUIRE(material);
                const auto* techset = material->Asset()->techniqueSet;
                REQUIRE(techset);
                const auto* loadedTechset = loadedZone->m_pools.template GetAsset<DestinationTechsetAsset_t>(TechsetName(techset->name));
                REQUIRE(loadedTechset);
                CHECK(loadedTechset->Asset() == techset);
                for (auto i = 0u; i < material->Asset()->textureCount; i++)
                    REQUIRE(material->Asset()->textureTable[i].u.image);

                if constexpr (std::is_same_v<DestinationTechsetAsset_t, IW4::AssetTechniqueSet>)
                {
                    if (const auto* family = porting::iw3_iw4::FindIw4LitFamily(techset->name))
                        CHECK(!porting::iw3_iw4::CheckLitTechset(*techset, *family, lookup));
                    else
                        CHECK(!porting::iw3_iw4::Check2dTechset(*techset, lookup));
                }
                else
                {
                    if (const auto* family = porting::iw3_iw4::FindIw3LitFamily(techset->name))
                        CHECK(!porting::iw3_iw4::CheckLitTechset(*techset, *family));
                    else
                        CHECK(!porting::iw3_iw4::Check2dTechset(*techset));
                }
            }
        }

        auto coveredModels = 0u;
        std::map<std::string, unsigned> blockingFamilies;
        std::map<std::string, unsigned> soleBlockers;
        for (const auto& [model, blockers] : modelBlockers)
        {
            if (blockers.empty())
                coveredModels++;
            for (const auto& blocker : blockers)
                blockingFamilies[blocker]++;
            if (blockers.size() == 1)
                soleBlockers[*blockers.begin()]++;
        }

        std::cout << std::format("{} -> {}: {} of {} materials ported, {} of them use a supported technique set\n",
                                 IGame::GetGameById(sourceGame)->GetShortName(),
                                 IGame::GetGameById(destinationGame)->GetShortName(),
                                 portedCount,
                                 materialCount,
                                 supportedCount);
        for (const auto& [family, count] : portedByFamily)
            std::cout << std::format("  ported {} x {}\n", count, family);
        std::cout << std::format(
            "  {} of {} ported materials with one same-named stock destination material of the same images match it\n", matchingCount, comparedCount);
        for (const auto& [mismatch, count] : mismatches)
            std::cout << std::format("  mismatch {} x {} (for example {})\n", count, mismatch, mismatchExamples.at(mismatch));
        for (const auto& [error, count] : failures)
        {
            if (count >= 3 || error.find("no ") == std::string::npos)
                std::cout << std::format("  {} x {}\n", count, error);
        }
        std::cout << std::format("  models: {} of {} have every material supported\n", coveredModels, modelBlockers.size());
        std::vector<std::pair<unsigned, std::string>> blockers;
        for (const auto& [family, count] : blockingFamilies)
            blockers.emplace_back(count, family);
        std::ranges::sort(blockers, std::greater());
        for (auto i = 0u; i < blockers.size() && i < 15u; i++)
        {
            const auto sole = soleBlockers.contains(blockers[i].second) ? soleBlockers.at(blockers[i].second) : 0u;
            std::cout << std::format("    blocks {} models ({} alone): {}\n", blockers[i].first, sole, blockers[i].second);
        }
    }

    TEST_CASE("Stock IW3 materials port to IW4", "[.stock][porting][iw3][iw4][material][zoneshard]")
    {
        PortStockMaterials<IW3::AssetMaterial, IW3::AssetXModel, IW4::AssetMaterial, IW4::AssetTechniqueSet>(
            GameId::IW3, GameId::IW4, "OAT_IW3_PATH", "OAT_IW4_PATH", IW3_ZONES, IW4_ZONES, IW4::TECHNIQUE_COUNT, {"mp_brecourt"});
    }

    TEST_CASE("Stock IW4 materials port to IW3", "[.stock][porting][iw4][iw3][material][zoneshard]")
    {
        PortStockMaterials<IW4::AssetMaterial, IW4::AssetXModel, IW3::AssetMaterial, IW3::AssetTechniqueSet>(
            GameId::IW4, GameId::IW3, "OAT_IW4_PATH", "OAT_IW3_PATH", IW4_ZONES, IW3_ZONES, IW3::TECHNIQUE_COUNT, {"mp_showdown"});
    }
} // namespace
